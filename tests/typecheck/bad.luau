--!strict
local api = require("./bindings")
local point: api.Point = api.Point.new(3, 4)
local text: string = point.x
point.squared = 2
return api.label(true)
