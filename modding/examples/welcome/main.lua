-- says hi to whoever joins, does /rules too. copy this folder into mods/
webfishing.on("join", function(name)
    webfishing.say("welcome to the pond, " .. name .. "!")
end)

webfishing.on("command", function(word, rest, name)
    if word == "rules" then
        webfishing.say("be nice, share the good spots.")
        return true  -- we took it, dont send it as chat
    end
end)
