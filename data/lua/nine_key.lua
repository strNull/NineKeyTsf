-- Add whole-word alternatives inside Rime's menu. Rime still owns selection,
-- paging and commit. No candidate side list in the TSF front end.
local M = {}
local phone = {}
for i = 1, 26 do phone[string.char(96+i)] = ("22233344455566677778889999"):sub(i,i) end

-- Per-process read-only index. Offsets are relative to the end of the
-- first line. Never execute a generated word list or a user-supplied entry.
local offsets, terms
local function technical(code)
    if not offsets then
        offsets = {}
        terms = io.open(rime_api.get_shared_data_dir() .. "/nine_key_terms.tsv", "rb")
        if terms then
            local header = terms:read("*l") or ""
            for prefix, pos in header:gmatch("([2-9]+)=(%d+)") do
                offsets[prefix] = #header + 1 + tonumber(pos)
            end
        end
    end
    local pos = offsets[code:sub(1,3)]
    if not pos or not terms:seek("set", pos) then return end
    local row = terms:read("*l")
    return row and row:match("\t" .. code .. "=([^\t]+)")
end

local function memory(env)
    if not env.memory then
        env.memory = Memory(env.engine, env.engine.schema, "nine_key_alias")
    end
    return env.memory
end

local function eligible(text)
    local n = utf8.len(text)
    if not n or n < 3 or n > 6 then return false end
    for _, c in utf8.codes(text) do
        if c < 0x3400 or c > 0x9fff or (c > 0x4dbf and c < 0x4e00) then return false end
    end
    return true
end

local function remember(ctx, env)
    if not ctx:get_option("nine_key_learn") or ctx:get_option("private_mode") then return end
    local seg = ctx.composition:back()
    local cand = seg and seg:get_selected_candidate()
    if not cand or cand.start ~= 0 or cand._end ~= #ctx.input then return end
    local text = ctx:get_commit_text()
    if cand.text ~= text or not eligible(text) then return end
    local aliases = {}
    if cand.type == "nk_term" or cand.type == "nk_learned" then
        aliases[ctx.input] = true
    elseif cand.type == "phrase" or cand.type == "user_phrase" or cand.type == "sentence" then
        -- Use the selected reading, never guess polyphones from the output.
        local full, short = {}, {}
        for syllable in cand.comment:gmatch("[a-z]+") do
            full[#full+1] = syllable:gsub(".",phone)
            short[#short+1] = full[#full]:sub(1,1)
        end
        if #full ~= utf8.len(text) then return end
        aliases[table.concat(short)] = true
        for i = 1, #full-1 do
            aliases[table.concat(full,"",1,i)..table.concat(short,"",i+1)] = true
            aliases[table.concat(short,"",1,i)..table.concat(full,"",i+1)] = true
        end
        aliases[table.concat(full)] = nil
    else
        return -- including the user's fixed phrases
    end
    for code in pairs(aliases) do
        local entry = DictEntry()
        entry.text, entry.weight, entry.custom_code = text, 1, code .. " "
        memory(env):update_userdict(entry, 1, "")
    end
end

function M.init(env)
    env.conn = env.engine.context.commit_notifier:connect(function(ctx)
        -- A missing optional dictionary must not prevent the host commit.
        pcall(remember,ctx,env)
    end)
end

function M.fini(env)
    if env.conn then env.conn:disconnect() end
    if env.memory then env.memory:disconnect() end
end

local function alternatives(env, code, ctx)
    local result, seen, repeated = {}, {}, false
    local function add(word, kind, count)
        if not seen[word] and eligible(word) then
            seen[word] = true
            result[#result+1] = Candidate(kind,0,#code,word,"")
            if #result == 1 then repeated = (count or 0) >= 2 end
        end
    end
    if ctx:get_option("nine_key_has_aliases") then
        local mem = memory(env)
        if mem:user_lookup(code,false) then
            for entry in mem:iter_user() do
                if entry.remaining_code_length == 0 then add(entry.text,"nk_learned",entry.commit_count) end
                if #result >= 3 then break end
            end
        end
    end
    local row = technical(code)
    if row then
        for word in row:gmatch("%S+") do
            if #result >= 3 then break end
            add(word,"nk_term")
        end
    end
    return result, repeated
end

local function rank(cand, best, repeated, code)
    local native = cand:get_genuine() or cand
    local exact = (native.comment:gsub(" ",""):gsub(".",phone)) == code
    local personal = best.type == "nk_learned"
    -- Preserve room for homophones. A fully spelled native phrase or a
    -- three-key phrase already matching every initial gets just one hint.
    if not personal and native.type == "phrase" and
        (exact or (#code == 3 and utf8.len(cand.text) == #code)) then
        return true, 1
    end
    -- A shortcut is never stronger than a manual entry or Rime's personal
    -- first choice. Only compare against standard script translator results.
    if cand.text == best.text or (native.type ~= "phrase" and native.type ~= "sentence") then
        return true, 3
    end
    if not exact then return false, 3 end
    if not personal or utf8.len(cand.text) == 1 then return true, 3 end
    -- A full spelling of a known word needs stronger evidence than a
    -- sentence assembled by the decoder.
    return native.type ~= "sentence" and not repeated, 3
end

function M.func(input,env)
    local ctx = env.engine.context
    local code = ctx.input
    local seg = ctx.composition:back()
    local first = seg and seg._end == #code and #code >= 3 and #code <= 31 and code:match("^[2-9]+$")
    local hint, native_count = nil, 0
    for cand in input:iter() do
        -- Skip selected prefixes and explicit pinyin. Insert only when
        -- consuming the entire numeric composition, before uniquifier.
        if first and cand.start == 0 then
            local ok, extra, repeated = pcall(alternatives,env,code,ctx)
            if ok and #extra > 0 then
                local keep, limit = rank(cand,extra[1],repeated,code)
                -- At most one alternative ahead of the original default.
                if not keep then yield(extra[1]) end
                yield(cand)
                if limit == 1 then
                    -- Keep the native first row. The first cell below it
                    -- takes one press of the large numpad + key to reach.
                    if extra[1].text ~= cand.text then hint = extra[1] end
                else
                    for i = keep and 1 or 2, #extra do
                        if extra[i].text ~= cand.text then yield(extra[i]) end
                    end
                end
            else yield(cand) end
        else yield(cand) end
        first = false
        if hint then
            native_count = native_count + 1
            if cand.text == hint.text then hint = nil
            elseif native_count == 4 then yield(hint) hint = nil end
        end
    end
    if hint then yield(hint) end
end

return M
