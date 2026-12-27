-- type /roll or /roll 20. copy this folder into mods/
webfishing.on("command", function(word, rest, name)
    if word ~= "roll" then return end
    local sides = math.floor(tonumber(rest) or 6)
    if sides < 2 or sides > 1000 then sides = 6 end
    webfishing.say(name .. " rolled " .. math.random(sides) .. " (d" .. sides .. ")")
    return true
end)
