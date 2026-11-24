local content = module.require("modules/model.lua")

return {
    ["adding a todo trims text and advances the id"] = function()
        local todos, nextId = content.addTodo({}, "  buy milk  ", 1)
        assert(#todos == 1)
        assert(todos[1].text == "buy milk")
        assert(todos[1].done == false)
        assert(nextId == 2)
    end,

    ["adding blank text is a no-op"] = function()
        local todos, nextId = content.addTodo({}, "   ", 7)
        assert(#todos == 0)
        assert(nextId == 7)
    end,

    ["toggling only flips the matching todo"] = function()
        local todos = {
            { id = "1", text = "a", done = false },
            { id = "2", text = "b", done = false },
        }
        local updated = content.toggleTodo(todos, "2")
        assert(updated[1].done == false)
        assert(updated[2].done == true)
        assert(todos[2].done == false, "input list must stay untouched")
        local again = content.toggleTodo(updated, "2")
        assert(again[2].done == false)
    end,

    ["removing and clearing completed todos keeps order"] = function()
        local todos = {
            { id = "1", text = "a", done = true },
            { id = "2", text = "b", done = false },
            { id = "3", text = "c", done = true },
        }
        local removed = content.removeTodo(todos, "2")
        assert(#removed == 2 and removed[1].id == "1" and removed[2].id == "3")
        local cleared = content.clearCompletedTodos(todos)
        assert(#cleared == 1 and cleared[1].id == "2")
    end,

    ["todo counts report done and total"] = function()
        local done, total = content.todoCounts({
            { done = true }, { done = false }, { done = true },
        })
        assert(done == 2 and total == 3)
    end,

    ["todo text is capped and newlines collapse"] = function()
        local long = string.rep("x", 400)
        local todos = content.normalizeTodos({
            { id = "1", text = "line one\nline two", done = false },
            { id = "2", text = long, done = false },
        })
        assert(todos[1].text == "line one line two")
        assert(#todos[2].text == 240, "text must be bounded to 240 bytes")
    end,
}
