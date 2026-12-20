--!strict
local api = require("./bindings")
local point: api.Point = api.Point.new(3, 4)
point.x = 5
local squared: number = point:lengthSquared()
local text: string = api.label(squared)
local text2: string = api.label("hello")
local readonly: number = point.squared
local maybe: number? = api.maybe(nil)
local described: boolean = api.describe(true)
return text .. text2 .. tostring(readonly) .. tostring(maybe) .. tostring(described)
