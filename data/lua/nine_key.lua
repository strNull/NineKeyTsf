-- The Rime menu owns candidate selection, paging and commit.
local M = {}
local phone, letters = {}, {}
for i = 1, 26 do
    local letter = string.char(96+i)
    local digit = ("22233344455566677778889999"):sub(i,i)
    phone[letter], letters[digit] = digit, (letters[digit] or "") .. letter
end

-- Only immutable public data may survive a composition. Offsets are
-- UTF-8 bytes relative to the header end. Older indexes have digits only.
local offsets, terms, bucket, block, contexts
local function openTerms()
    if offsets then return end
    offsets = {}
    terms = io.open(rime_api.get_shared_data_dir() .. "/nine_key_terms.tsv", "rb")
    if terms then
        local header = terms:read("*l") or ""
        for prefix, pos in header:gmatch("([^\t=]+)=(%d+)") do
            -- Leave the thousands of context offsets in the header.
            if prefix:sub(1,1) == "~" then
                contexts = header
                break
            end
            offsets[prefix] = #header + 1 + tonumber(pos)
        end
    end
end

local function technical(code)
    openTerms()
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

-- An abbreviated last syllable can keep abbreviation edges alive across
-- the entire Rime syllable graph. Use an equally weighted fuzzy spelling
-- only in the translator's temporary query, so complete earlier syllables
-- can still prune those edges. The real input, shortcuts and replay stay
-- numeric. Among these endings only "er" (37) can finish a full syllable.
local terminal = {["5"]="1", ["7"]="0", ["9"]="~"}
M.decode = {}
function M.decode.init(env)
    env.primary = Component.Translator(env.engine, "translator", "script_translator")
end

function M.decode.func(input, seg, env)
    local suffix = #input >= 10 and terminal[input:sub(-1)]
    local result
    if suffix and seg.start == 0 and seg._end == #input and
       input:sub(-2) ~= "37" and input:match("^[2-9]+$") then
        result = env.primary:query(input:sub(1,-2) .. suffix, seg)
    end
    local narrowed = result ~= nil
    if not result then result = env.primary:query(input, seg) end
    if result then
        local count = 0
        for item in result:iter() do
            yield(item)
            count = count + 1
            -- A full prefix may also encode several deliberate initials.
            -- Keep the normal page (8 plus lookahead) cheap, then offer
            -- original whole-input matches before more prefix fragments.
            -- The existing final uniquifier handles overlaps.
            if narrowed and count == 12 then
                local original = env.primary:query(input, seg)
                if original then
                    for other in original:iter() do
                        if other._end ~= #input then break end
                        yield(other)
                    end
                end
            end
        end
    end
end

function M.decode.fini(env)
    if env.primary then env.primary:disconnect() end
    env.primary = nil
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
    -- A'LAN, A'526 and A526 can all confirm the same full reading.
    -- Locked choices may clear a shortcut but must not create one.
    local locked = code:find("[A-Z]")
    if locked then code = digits(code:lower()) end
    if not code:match("^[2-9]+$") or #code < 3 or #code > 36 then return end
    local seg = ctx.composition:back()
    local cand = seg and seg:get_selected_candidate()
    if not cand or cand.start ~= 0 or cand._end ~= #ctx.input then return end
    -- A partially constrained suffix can still be an abbreviation.
    if locked and ctx.input:find("[2-9]") and digits(cand.comment) ~= code then return end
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
-- Run the wider search only for a whole numeric sentence with a complete reading.
-- Pass genuine Rime sentences through simplification and the normal menu
-- so the primary translator can learn a confirmed selection on replay.
M.more = {}

local function sentences(env, code, first)
    if not env.more then
        if env.engine.schema.config:get_bool("nine_key_more/enable_user_dict") ~= false then return end
        env.more = Component.Translator(env.engine, "nine_key_more", "script_translator")
    end
    -- Rime shares each word-graph edge across readings. Give shorter
    -- phrases more room per edge, but bound the cost of long inputs.
    -- Set both cases explicitly because the translator is reused.
    local length = utf8.len(first.text)
    env.more.max_homophones = length >= 3 and length <= 6 and 12 or 8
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

-- Wanxiang triples consist exclusively of three-byte Han characters.
-- Keep at most 64 public rows, never input strings or user entries.
local rows, order, nextRow = {}, {}, 1
local function contextRow(head)
    if rows[head] then return rows[head] end
    local _, last = contexts:find(head .. "=", 1, true)
    if not last then return false end
    local offset, stop = contexts:match("^(%d+)()", last+1)
    local following = contexts:match("^\t~...=(%d+)", stop)
    if not terms:seek("set", #contexts + 1 + tonumber(offset)) then return nil end
    -- Read the complete bucket in one call. Bound the request even if
    -- the directory was damaged. The final bucket has no successor.
    local size = following and tonumber(following) - tonumber(offset) - 1
    if size and (size < 13 or size > 1024*1024) then return nil end
    local row = terms:read(size or "*l")
    if not row or (size and #row ~= size) or row:sub(1,6) ~= head.."= " or
       (#row-6) % 7 ~= 0 then return nil end
    if order[nextRow] then rows[order[nextRow]] = nil end
    rows[head], order[nextRow] = row, head
    nextRow = nextRow % 64 + 1
    return row
end

-- Each sorted suffix has six UTF-8 bytes and a space. Big-endian
-- comparison preserves ordinal Han order regardless of process locale.
local function containsPair(row, text, pos)
    local key = string.unpack(">I6", text, pos)
    local low, high = 0, (#row-6)//7 - 1
    while low <= high do
        local mid = (low + high)//2
        local value = string.unpack(">I6", row, 7+7*mid)
        if value == key then return true end
        if value < key then low = mid+1 else high = mid-1 end
    end
    return false
end

local function coverage(text)
    local hits = 0
    for i = 1, #text-8, 3 do
        local row = contextRow("~" .. text:sub(i,i+2))
        if row == nil then return nil end
        if row and containsPair(row, text, i+3) then hits = hits + 1 end
    end
    return hits
end

-- Read only public terms, once per Lua state. Older indexes have no
-- segment row and retain the previous scoring rule.
local segments
local function loadSegments()
    if segments ~= nil then return end
    segments = false
    local offset = contexts:match("\t@=(%d+)$")
    if not offset or not terms:seek("set", #contexts + 1 + tonumber(offset)) then return end
    local row = terms:read("*l")
    if not row or row:sub(1,3) ~= "@= " or row:sub(-1) ~= " " then return end
    segments = {}
    for text in row:gmatch(" ([^ ]+)") do segments[text] = true end
end

-- Weak sentence-boundary evidence, never a replacement for a selected
-- reading. Only penalize a standalone initial particle, not a word
-- beginning with the same character.
local modal = "吗呢吧啊呀嘛啦哇哦呗哟喽嘞哩诶"
local particles = modal .. "的了着"
local function unlearned(cand)
    local sentence = cand:to_sentence()
    if not sentence or #cand.text ~= 3 * utf8.len(cand.text) then return end
    local parts = sentence.entrys
    local count, bytes = 0, 0
    for _,part in ipairs(parts) do
        if part.commit_count > 0 then return end
        if segments and segments[part.text] then
            count, bytes = count + 1, bytes + #part.text
        end
    end
    local initial = parts[1] and parts[1].text
    local penalty = initial and #initial == 3 and particles:find(initial, 1, true) and 2 or 0
    -- Compare particles only when BOTH endings are single tokens.
    -- Never split a lexical ending or mistake a suffix for a question.
    local last = parts[#parts] and parts[#parts].text
    local ending
    if last and #last == 3 then ending = modal:find(last, 1, true) and 1 or 0 end
    return sentence.weight, #parts, bytes * 2 >= #cand.text and count or 0, penalty, ending
end

local function betterSentence(first, more)
    openTerms()
    if not contexts then return end
    loadSegments()
    local primary, count, domain, initial, ending = unlearned(first)
    if not primary then return end
    local support = coverage(first.text)
    if not support then return end
    local winner, best = nil, 0
    for i,cand in ipairs(more) do
        local alt, size, matches, penalty, tail = unlearned(cand)
        if alt then
            local gain = alt - primary
            local shorter = (#first.text - #cand.text) / 3
            local compact = segments and size < count
            if shorter == 0 or compact then
                local hits = coverage(cand.text)
                if not hits then return end
                if shorter == 0 then
                    -- Do not discard the original's only evidence merely
                    -- because a different reading changed the segmentation.
                    if support == 0 or hits == 0 or count == size then
                        gain = gain + math.min(2, hits - support)
                    end
                    if #first.text >= 9 and tail and ending and tail ~= ending then
                        if first.text:sub(1,-4) == cand.text:sub(1,-4) then
                            gain = gain + 3 * (tail - ending)
                        elseif hits >= support then
                            gain = gain + 2 * (tail - ending)
                        end
                    end
                end
                if compact and hits >= support then
                    gain = gain + 0.5 * math.min(2, count - size)
                end
            end
            if #first.text >= 9 and #cand.text >= 9 then gain = gain + initial - penalty end
            if shorter ~= 0 then
                -- A full T9 code can split a single syllable into several.
                gain = gain + 2 * math.min(2, shorter)
            end
            -- Technical terms must cover at least half the candidate.
            -- Cap the difference even if a long sentence contains many.
            if matches ~= domain then gain = gain + (matches > domain and 2 or -2) end
            if gain > best then winner, best = i, gain end
        end
    end
    return winner
end

function M.more.func(input, env)
    local first = true
    local deferred, offset, native
    for cand in input:iter() do
        local more
        if first and cand.type == "sentence" and cand.start == 0 then
            local code = env.engine.context.input
            -- Require an exact reading, independent of the replay's learn flag.
            if #code >= 6 and cand._end == #code and code:match("^[2-9]+$") and digits(cand.comment) == code then
                local ok, list = pcall(sentences, env, code, cand)
                if ok then more = list end
            end
        end
        local promoted = false
        if more and #more > 0 then
            local ok, index = pcall(betterSentence, cand, more)
            if ok and index then
                yield(table.remove(more, index))
                promoted = true
            end
        end
        yield(cand)
        if more then
            -- Score the wider beam, but keep two native entries ahead
            -- of overflow sentences for partial selection and readings.
            local limit = promoted and 4 or 5
            for i=1,math.min(limit, #more) do yield(more[i]) end
            if #more > limit then deferred, offset, native = more, limit + 1, 2 end
        elseif deferred then
            native = native - 1
            if native == 0 then
                for i=offset,#deferred do yield(deferred[i]) end
                deferred = nil
            end
        end
        first = false
    end
    if deferred then
        for i=offset,#deferred do yield(deferred[i]) end
    end
end

function M.more.fini(env)
    env.more = nil
end

-- Only plain dictionary words among the first eight raw entries may move.
-- Final de-duplication can only bring these entries closer to the front.
-- This excludes learned words, shortcuts, fixed phrases and Beta.6 sentences.
M.context = {}
function M.context.tags_match(_, env)
    local left = env.engine.context:get_property("nine_key_left")
    return left ~= nil and left ~= ""
end

local function plainWord(cand, code)
    if cand.type ~= "phrase" or cand.start ~= 0 or cand._end ~= #code or
       digits(cand.comment) ~= code then return end
    local word = cand:get_genuine():to_phrase()
    if word and word.entry.commit_count == 0 then return word.weight end
end

local function suggestion(env, ctx, code)
    if not env.translator then
        if env.engine.schema.config:get_bool("nine_key_context/enable_user_dict") ~= false then return end
        env.translator = Component.Translator(env.engine, "nine_key_context", "script_translator")
    end
    local result = env.translator:query(code, ctx.composition:back())
    if not result then return end
    local best, score
    for cand in result:iter() do
        if not best then
            score = plainWord(cand, code)
            if not score then return end
            best = cand.text
        else
            local second = cand:to_phrase()
            if second and score - second.weight >= 1 then
                return best, score, score - second.weight
            end
            return
        end
    end
end

local function advise(env, code, left)
    local ctx = env.engine.context
    local history = ctx.commit_history
    -- Rime consults latest_text(). Borrow that field during this synchronous
    -- read only. Pushing into a full history would evict an unrelated record,
    -- and skipping a full history would change the menu on repeated rejection.
    local last = history:back()
    local saved = last and last.text
    if last then last.text = left else history:push("phrase", left) end
    local ok, word, score, margin = pcall(suggestion, env, ctx, code)
    if last then last.text = saved else history:pop_back() end
    if ok then return word, score, margin end
end

-- Single-character alternatives are common even at incidental prefixes.
-- Require a public triple spanning the boundary before asking the grammar.
local function boundaryHits(left, text)
    openTerms()
    if not contexts then return 0 end
    return coverage(left:sub(-6) .. text:sub(1,6)) or 0
end

-- Compare the challenger's original deficit with its contextual lead.
-- These are differences of Rime weights, not probabilities. Only read
-- the public index when the evidence can actually change the decision.
local function confident(left, text, gap, gain, margin)
    if gain < 3 then
        return gap <= 1 and gain >= 2.5 and boundaryHits(left, text) == 2
    end
    if margin < gap or (gain < 3.5 and (gap >= 1 or margin < 2)) then
        return boundaryHits(left, text) > 0
    end
    return true
end

local function promote(page, env, code, left)
    local first = page[1]
    local base = plainWord(first, code)
    if not base then return end
    local target, score, margin
    local weights = {base}
    for i=2,#page do
        local item = page[i]
        local weight = plainWord(item, code)
        weights[i] = weight
        if weight and item.text ~= first.text and base - weight <= 4 and
           (not target or item.text == target) and
           ((#first.text > 3 and #item.text > 3) or boundaryHits(left, item.text) > 0) then
            if not target then
                target, score, margin = advise(env, code, left)
                if not target or target == first.text or score <= base then return end
            end
            if item.text == target then
                -- A large lead over the context runner-up can just mean
                -- that it was penalized. Require the word's own gain too.
                if not confident(left, target, base - weight, score - weight, margin) then return end
                -- A previous shortcut with identical text must remain the
                -- object selected by Rime's downstream uniquifier.
                for j=2,i-1 do
                    if page[j].text == target then return end
                end
                local moving = item
                for j=1,i-1 do
                    if weights[j] then page[j], moving = moving, page[j] end
                end
                page[i] = moving
                return
            end
        end
    end
end

function M.context.func(input, env)
    local ctx = env.engine.context
    local left = ctx:get_property("nine_key_left")
    local code = ctx.input
    local page
    if left and left ~= "" and #code >= 2 and #code <= 16 and code:match("^[2-9]+$") then
        page = {}
    end
    for cand in input:iter() do
        if not page then
            yield(cand)
        else
            page[#page+1] = cand
            if #page == 8 or (#page == 1 and cand.type ~= "phrase") then
                if #page > 1 then pcall(promote, page, env, code, left) end
                for _,item in ipairs(page) do yield(item) end
                page = nil
            end
        end
    end
    if page and #page > 0 then
        pcall(promote, page, env, code, left)
        for _,item in ipairs(page) do yield(item) end
    end
end

function M.context.fini(env)
    env.translator = nil
end

return M
