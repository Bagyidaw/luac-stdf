Stdf = require "stdf"

local filename = arg[1] or error("need 1 argument ")

for p in Stdf.stdf_iter_from_file(filename) do
    local rec_typ = p["rec_typ"]
    if rec_typ == nil then
    	error("should never happened!")
    end

end 
