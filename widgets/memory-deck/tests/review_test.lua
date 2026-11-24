local content = module.require("modules/model.lua")

return {
    ["reviewing an unremembered card moves it to the back"] = function()
        local cards = {
            { id = "c1", front = "one", back = "eins", state = "new",
                reviews = 0 },
            { id = "c2", front = "two", back = "zwei", state = "new",
                reviews = 0 },
        }
        local updated, reviewed = content.review(cards, 1, false)
        assert(reviewed.state == "learning")
        assert(reviewed.reviews == 1)
        assert(updated[1].id == "c2", "failed card must move to the back")
        assert(updated[2].id == "c1")
    end,

    ["reviewing a remembered card keeps its position"] = function()
        local cards = {
            { id = "c1", front = "one", back = "eins", state = "new",
                reviews = 0 },
            { id = "c2", front = "two", back = "zwei", state = "new",
                reviews = 0 },
        }
        local updated = content.review(cards, 1, true)
        assert(updated[1].id == "c1")
        assert(updated[1].state == "known")
        assert(updated[1].reviews == 1)
    end,

    ["review never mutates the input deck"] = function()
        local cards = {
            { id = "c1", front = "one", back = "eins", state = "new",
                reviews = 0 },
        }
        content.review(cards, 1, true)
        assert(cards[1].state == "new", "input deck must stay untouched")
        assert(cards[1].reviews == 0)
    end,

    ["first open index skips mastered cards"] = function()
        local cards = {
            { id = "c1", front = "a", back = "b", state = "known",
                reviews = 3 },
            { id = "c2", front = "c", back = "d", state = "learning",
                reviews = 1 },
        }
        assert(content.firstOpenIndex(cards) == 2)
        cards[2].state = "known"
        assert(content.firstOpenIndex(cards) == nil)
        assert(content.firstOpenIndex({}) == nil)
    end,

    ["progress counts mastered cards"] = function()
        local known, total = content.progress({
            { state = "known" },
            { state = "new" },
            { state = "known" },
        })
        assert(known == 2 and total == 3)
    end,

    ["generated cards are bounded and blank entries dropped"] = function()
        local cards = {}
        for index = 1, 60 do
            cards[index] = { front = "front " .. index,
                back = "back " .. index }
        end
        cards[2] = { front = "  ", back = "orphan" }
        local normalized = content.normalizeCards(cards)
        assert(#normalized == content.MAX_CARDS,
            "deck must be capped at MAX_CARDS")
        for _, card in ipairs(normalized) do
            assert(card.front ~= "" and card.back ~= "",
                "blank cards must be dropped")
        end
    end,

    ["duplicate ids are made unique"] = function()
        local cards = content.normalizeCards({
            { id = "dup", front = "a", back = "b" },
            { id = "dup", front = "c", back = "d" },
        })
        assert(#cards == 2)
        assert(cards[1].id ~= cards[2].id,
            "duplicate ids would break review targeting")
    end,
}
