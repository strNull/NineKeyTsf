-- The Rime menu owns candidate selection, paging and commit.
local M = {}
local phone, letters = {}, {}
for i = 1, 26 do
    local letter = string.char(96+i)
    local digit = ("22233344455566677778889999"):sub(i,i)
    phone[letter], letters[digit] = digit, (letters[digit] or "") .. letter
end

-- Only immutable public data may survive a composition. Cache one bucket
-- across keystrokes. Offsets are UTF-8 bytes relative to the header end.
local offsets, terms, bucket, block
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
    local prefix = code:sub(1,3)
    local pos = offsets[prefix]
    if not pos then return end
    if bucket ~= prefix then
        if not terms:seek("set",pos) then return end
        block = terms:read("*l") or ""
        bucket = prefix
    end
    local _, start = block:find("\t" .. code .. "=",1,true)
    if start then return block:sub(start+1,(block:find("\t",start+1,true) or #block+1)-1) end
end

local function memory(env, name)
    if not env[name] then
        local mem = Memory(env.engine,env.engine.schema,name)
        -- No custom memorizer callback. Keep the handle valid for the menu
        -- coroutine and disconnect it in fini, before the lease is released.
        env[name] = mem
    end
    return env[name]
end

local function eligible(text)
    local n = utf8.len(text)
    if not n or n < 3 or n > 12 then return false end
    for _, c in utf8.codes(text) do
        if c < 0x3400 or c > 0x9fff or (c > 0x4dbf and c < 0x4e00) then return false end
    end
    return true
end

local function digits(spelling)
    return (spelling:gsub("[ ']",""):gsub(".",phone))
end

-- Derive aliases from verified words, never from zero-count fragments.
-- A full syllable or just its initial can lead into the next key.
-- Reject other prefixes before generating any variants. Bound the lookups
-- even on old profiles. Explicit preferences never go through this scan.
local function infer(mem, prefix)
    local index = {}
    local dict = mem.user_dict
    if not dict or not dict.loaded or dict.tick == 0 then return index end
    local function add(code, entry)
        if code:sub(1,3) ~= prefix then return end
        local words = index[code] or {}
        words[entry.text] = math.max(words[entry.text] or -math.huge,entry.weight)
        index[code] = words
    end
    local second = prefix:sub(2,2)
    for letter in letters[prefix:sub(1,1)]:gmatch(".") do
        local entries = dict:lookup_words(letter,true,512)
        for e in entries:iter() do
            if e.commit_count > 0 and eligible(e.text) then
                local spelling = e.custom_code
                if phone[spelling:sub(2,2)] == second or phone[spelling:match(" ([a-z])")] == second then
                    local full, short = {}, {}
                    for syllable in spelling:gmatch("[a-z]+") do
                        full[#full+1] = digits(syllable)
                        short[#short+1] = full[#full]:sub(1,1)
                    end
                    if #full == utf8.len(e.text) then
                        add(table.concat(short),e)
                        if #full > 6 then
                            -- For longer expressions keep just initials and
                            -- two complete syllables followed by initials.
                            add(table.concat(full,"",1,2)..table.concat(short,"",3),e)
                        else
                            for i = 1, #full-1 do
                                add(table.concat(full,"",1,i)..table.concat(short,"",i+1),e)
                                add(table.concat(short,"",1,i)..table.concat(full,"",i+1),e)
                            end
                        end
                    end
                end
            end
        end
    end
    return index
end

local function exact(mem, code)
    if mem:user_lookup(code,false) then
        for entry in mem:iter_user() do
            if entry.remaining_code_length == 0 and entry.commit_count > 0 and eligible(entry.text) then
                return entry.text
            end
        end
    end
end

local function update(mem, code, text, count)
    local entry = DictEntry()
    entry.text, entry.weight, entry.custom_code = text, 1, code .. " "
    mem:update_userdict(entry,count,"")
end

-- A user-picked abbreviation and a spelling inferred from a full word are
-- distinct. Only one code-specific preference survives an explicit correction.
local function remember(ctx,env)
    if not ctx:get_option("nine_key_learn") or ctx:get_option("private_mode") then return end
    local code = ctx.input
    -- A fully locked reading replaces the digits with A'LAN etc. A commit
    -- may clear an old preference, but must not train a new abbreviation.
    local locked = code:match("^[A-Z']+$")
    if locked then code = digits(code:lower()) end
    if not code:match("^[2-9]+$") or #code < 3 or #code > 36 then return end
    local seg = ctx.composition:back()
    local cand = seg and seg:get_selected_candidate()
    if not cand or cand.start ~= 0 or cand._end ~= #ctx.input then return end
    local text = ctx:get_commit_text()
    if cand.text ~= text then return end
    local kind = cand.type
    local native = kind == "phrase" or kind == "user_phrase" or kind == "sentence"
    if not native and kind ~= "nk_term" and kind ~= "nk_full" and kind ~= "nk_personal" then return end
    local mem = memory(env,"nine_key_signal")
    local key = "~nk3" .. code
    local old = exact(mem,key)
    -- Only protect a full spelling that actually displaced an active
    -- abbreviation. A later one-off selection of that shortcut may write
    -- text, but should not immediately undo the correction.
    local guard = "~nk4r" .. code
    if old and old ~= text then
        update(mem,key,old,-1)
        if locked or ((native or kind == "nk_full") and digits(cand.comment) == code) then
            update(mem,guard,old,1)
        end
    end
    if locked or not eligible(text) then return end
    if kind == "nk_full" then
        if digits(cand.comment) == code then update(mem,cand.comment,text,1) end
    elseif not native or (cand.comment ~= "" and digits(cand.comment) ~= code) then
        local previous = exact(mem,guard)
        if previous then
            update(mem,guard,previous,-1)
            if not old and previous == text then return end
        end
        update(mem,key,text,1)
    end
end

function M.init(env)
    env.conn = env.engine.context.commit_notifier:connect(function(ctx)
        pcall(remember,ctx,env)
    end)
end

function M.fini(env)
    if env.conn then env.conn:disconnect() end
    if env.nine_key_signal then env.nine_key_signal:disconnect() end
    if env.nine_key_alias then env.nine_key_alias:disconnect() end
    env.index, env.nine_key_signal, env.nine_key_alias = nil,nil,nil
end

local function alternatives(env,code,ctx)
    local result, seen = {}, {}
    local function add(word, source, reading)
        if word and not seen[word] and eligible(word) then
            seen[word] = true
            local kind = source == "F" and "nk_full" or
                         (source == "C" or source == "W") and "nk_term" or "nk_personal"
            local item = Candidate(kind,0,#code,word,reading or "")
            result[#result+1] = {word=word, source=source, item=item}
        end
    end
    if ctx:get_option("nine_key_profile") then
        local mem = memory(env,"nine_key_signal")
        add(exact(mem,"~nk3"..code),"active")
        local prefix = code:sub(1,3)
        if env.prefix ~= prefix then
            env.index = infer(mem,prefix)
            env.prefix = prefix
        end
        local scores = env.index[code]
        if scores then
            local list = {}
            for word in pairs(scores) do list[#list+1] = word end
            table.sort(list,function(a,b)
                if scores[a] == scores[b] then return a < b end
                return scores[a] > scores[b]
            end)
            for i = 1,math.min(#list,8) do add(list[i],"inferred") end
        end
        if ctx:get_option("nine_key_has_aliases") then
            add(exact(memory(env,"nine_key_alias"),code),"legacy")
        end
    end
    local row = technical(code)
    if row then
        for field in row:gmatch("%S+") do
            local source, word, reading = field:match("^([CWF])([^:]+):?(.*)$")
            if source then add(word,source,(reading:gsub("'"," "))) end
        end
    end
    return result
end

-- Keep common single-character homophones on the original first page.
local function position(cand,best,code)
    local native = cand:get_genuine() or cand
    local kind = native.type
    if kind ~= "phrase" and kind ~= "sentence" and kind ~= "user_phrase" then return 4 end
    if best.source == "active" then return 0 end
    local complete = digits(native.comment) == code
    -- A sentence inferred from another spelling is weak evidence against
    -- an exact full reading. Explicit choices still take precedence.
    if best.source == "inferred" and utf8.len(best.word) > 6 and complete then return 1 end
    local learned = best.source == "inferred" or best.source == "legacy"
    if complete and utf8.len(cand.text) == 1 and not learned then return 8 end
    if kind == "user_phrase" or (complete and kind == "phrase") then
        return (learned or best.source == "F") and 1 or 4
    end
    if learned then return 0 end
    if complete and best.source ~= "F" then return 4 end
    if #code <= 4 and kind == "phrase" and utf8.len(cand.text) == #code then return 1 end
    return 0
end

function M.func(input,env)
    local ctx = env.engine.context
    local code = ctx.input
    local seg = ctx.composition:back()
    local whole = seg and seg._end == #code and #code >= 3 and #code <= 36 and code:match("^[2-9]+$")
    local extra, place, count, next_item = {}, 0, 0, 1
    for cand in input:iter() do
        if count == 0 and whole and cand.start == 0 then
            local ok, list = pcall(alternatives,env,code,ctx)
            if ok and #list > 0 then
                extra = list
                place = position(cand,list[1],code)
                if list[1].word == cand.text then next_item,place = 2,4
                elseif place == 0 then yield(list[1].item) next_item = 2 end
            end
        end
        yield(cand)
        count = count + 1
        if place < 8 and count == math.max(place,1) and next_item <= #extra then
            local limit = place == 4 and next_item or 3
            while next_item <= math.min(limit,#extra) do
                yield(extra[next_item].item)
                next_item = next_item + 1
            end
        end
        if count == 8 then
            for i=next_item,#extra do yield(extra[i].item) end
            next_item = #extra + 1
        end
    end
    for i=next_item,#extra do yield(extra[i].item) end
end
-- Keep the primary search and its first result intact. Run the wider
-- search only for a whole numeric sentence with a complete reading.
-- Pass genuine Rime sentences through simplification and the normal menu
-- so the primary translator can learn a confirmed selection on replay.
M.more = {}

local function sentences(env, code, first)
    if not env.more then
        if env.engine.schema.config:get_bool("nine_key_more/enable_user_dict") ~= false then return end
        env.more = Component.Translator(env.engine, "nine_key_more", "script_translator")
    end
    local result = env.more:query(code, env.engine.context.composition:back())
    if not result then return end
    local candidates = {}
    for alt in result:iter() do
        if alt.type ~= "sentence" then break end
        if alt.start == 0 and alt._end == #code and alt.text ~= first.text and digits(alt.comment) == code then
            candidates[#candidates+1] = alt
        end
    end
    return candidates
end

function M.more.func(input, env)
    local first = true
    for cand in input:iter() do
        yield(cand)
        if first and cand.type == "sentence" and cand.start == 0 then
            local code = env.engine.context.input
            -- Require an exact reading, independent of the replay's learn flag.
            if #code >= 6 and cand._end == #code and code:match("^[2-9]+$") and digits(cand.comment) == code then
                local ok, more = pcall(sentences, env, code, cand)
                if ok and more then
                    for _, alt in ipairs(more) do yield(alt) end
                end
            end
        end
        first = false
    end
end

function M.more.fini(env)
    env.more = nil
end

return M
