
local Stdf = {}

local struct = require "struct"

--[[
    cstdf_parser  userdata C struct state 
    int (*reader) (void *f,void *buf,int count);
    void *filehandle;
    int byte_order
    uint options;
    unsigned int ver;
    unsigned char* data;
    unsigned long rec_pos;
    unsigned long bytes_read;
    int error_code;

--]]
local pack = struct.pack
local unpack = struct.unpack

 function readOnly (t)
      local proxy = {}
      local mt = {       -- create metatable
        __index = t,
        __newindex = function (t,k,v)
          error("attempt to update a read-only table", 2)
        end
      }
      setmetatable(proxy, mt)
      return proxy
    end

local function mkrec(typ,sub)
    --return (typ << 8) | sub
    return pack("BB",typ,sub)
end 
local REC_FAR = mkrec(0,10)
local REC_PTR = mkrec(15,10)
local REC_MPR = mkrec(15,15)
local REC_FTR = mkrec(15,20)
local REC_MIR = mkrec(1,10)
local REC_ATR = mkrec(0,20)
local REC_FAR = mkrec(0,10)
local REC_SDR = mkrec(1,80)
local REC_RDR = mkrec(1,70)
local REC_WCR = mkrec(2,30)
local REC_PIR = mkrec(5,10)
local REC_PRR = mkrec(5,20)
local REC_WIR = mkrec(2,10)
local REC_WRR = mkrec(2,20)
local REC_HBR = mkrec(1,40)
local REC_SBR = mkrec(1,50)
local REC_MRR = mkrec(1,20)
local REC_DTR = mkrec(50,30)
local REC_PCR = mkrec(1,30)
local REC_PLR = mkrec(1,63)
local REC_TSR = mkrec(10,30)
local REC_PGR = mkrec(1,62)
local REC_PMR = mkrec(1,60)
local REC_GDR = mkrec(50,10)
local REC_BPS = mkrec(20,10)
local REC_EPS = mkrec(20,20)


local REC_NAMES =  {
    [REC_FAR] = "FAR",
    [REC_PTR] = "PTR",
    [REC_MIR] = "MIR",
    [REC_ATR] = "ATR",
    [REC_FAR] = "FAR",
    [REC_SDR] = "SDR",
    [REC_WCR] = "WCR",
    [REC_PIR] = "PIR",
    [REC_PRR] = "PRR",
    [REC_WIR] = "WIR",
    [REC_WRR] = "WRR",
    [REC_HBR] = "HBR",
    [REC_SBR] = "SBR",
    [REC_PCR] = "PCR",
    [REC_MRR] = "MRR",
    [REC_DTR] = "DTR",
    [REC_MPR] = "MPR",
    [REC_FTR] = "FTR",
    [REC_PLR] = "PLR",
    [REC_TSR] = "TSR",
    [REC_PGR] = "PGR",
    [REC_PMR] = "PMR",
    [REC_GDR] = "GDR",
    [REC_BPS] = "BPS",
    [REC_EPS] = "EPS",
    [REC_RDR] = "RDR",
}
local function revlookup(ar)
    local t = {}
   -- print("im called")
    for k,v in pairs(ar) do
    --print(string.format("init %d with %s",k,v))
    t[v] = k
    end 
    return t
end 


local REC_NAMES2CODE = revlookup(REC_NAMES)


 function record_iterator(filename,opts)

    local f = assert(io.open(filename, "rb"))
    
    local exclude_rec = {}
    local include_rec = {} 
    local filter_map = {}
    local default_action = true 
    local filter = false
    
    local init_filtermap = function(default_action) 
        for i = 0,0xFFFF do 
            local t = i >> 8 
            local s = i & 0x00FF
            filter_map[ pack("BB",t,s)] = default_action
        end 
    end 
    if opts and type(opts) == 'table' then 
        if opts['exclude'] then 
            init_filtermap(true)
            for i,v in ipairs(opts['exclude']) do 
                local k = REC_NAMES2CODE[v] or v 
               -- print(v .. "will be excluded")
                exclude_rec[k] = 1
                filter_map[k] = false
            end
            filter = true
        end 
        
        if opts['include'] then 
         --for i = 0, 0xFFFF do
           -- if filter_map[i] == nil then
          --  filter_map[i] = nil
           -- end
        --end
            init_filtermap(false)
            for i,v in ipairs(opts['include']) do 
                local k = REC_NAMES2CODE[v] or v 
                --print(v .. "will be included")
                include_rec[k] = 1
                filter_map[k] = true
            end
            filter = true
        end
        --    for k,v in pairs(REC_NAMES) do 
        --local t,s = string.byte(k),string.byte(k,2)
        --print(string.format("%s  filter_map %s key is %d %d",v, filter_map[k],t,s) )
         --end 

    end 
    

    local co = coroutine.create( function () 
    local block = 4
    local unpack_to_array = struct.unpack_to_array
    local stdf_read_ptr = struct.stdf_read_ptr
    local stdf_read_ftr = struct.stdf_read_ftr
    local stdf_read_mpr = struct.stdf_read_mpr
    local far = f:read(6)
    if #far ~= 6 then 
        error("Error reading FAR, not enough data for FAR")
    end 
    local rec_typ,rec_sub,cpu,ver = unpack("xxBBBB",far)
    local endian = ">"
    local R4 
    if cpu == 1 then 
     -- big endian
        header_fmt = ">I2BB"
        R4 = ">f"
    else
        header_fmt = "<I2BB"
        endian = "<"
        R4 = "<f"
    end
    if rec_typ ~= 0 and rec_sub ~= 10 then
        error("invalid file, expect to read FAR")
    end 
    
    local PTR_FIXED_FMT = endian .. "I4 B B B B f Bc0 "
    local PTR_OPT_FMT = endian .. "B b b b f f "
    local MIR_FIXED_FMT = endian .. "I4 I4 B B B B I2 B Bc0 Bc0 Bc0 Bc0 Bc0"
    local rec_count = {}
    local curr_count = 1   -- we read so far, for error reporting
  
    rec_count[ mkrec(rec_typ,rec_sub)] = 1 -- FAR 
    local curr_read = 6     -- bytes read so far
    local far_rectyp = string.sub(far,3,4)
    local far_rec = { rec_typ = far_rectyp , rec_len =2, cpu_type = cpu, stdf_ver = ver} 
    local pos = 1   -- lua string 1 base
    local t -- temp array to store unpack 
    if  filter_map[far_rectyp] then 
        coroutine.yield ( far_rec)
    end 
    while true do
        local bytes = f:read(block)
        curr_count = curr_count + 1
        if not bytes then break end
        if #bytes ~= block then 
            --error("expected to read " .. block .. " get only at position " .. string.len(bytes) )
            error(string.format("expected to read %d , get only %d at position %d rec # %d",block,string.len(bytes),curr_read,curr_count))
        end 
        local data_len,typ,s = unpack(header_fmt,bytes)
        --print(data_len,typ,s)
        curr_read = curr_read + block
        --local rec_typ = mkrec(typ,s)
        local rec_typ = string.sub(bytes,3)
        local c = rec_count[rec_typ] or 0
        rec_count[rec_typ] = c+1
        local rec_result
        --print(" read data body len " .. string.len(bytes))
        bytes = f:read(data_len)
        if not bytes then 
           -- print("incomplete record body read")
             error(string.format("incomplete record at position %d rec # %d",curr_read,curr_count))
        end
        if #bytes ~= data_len then 
            error(string.format("expected to read %d , get only %d at position %d rec # %d",block,string.len(bytes),curr_read,curr_count))

        end 
        pos = 1
        curr_read = curr_read + data_len 
        
        --[[ 
        if exclude_rec[rec_typ] then 
            goto continue_loop
        end 
        if  include_rec[rec_typ]  then 
            
        else 
            
        end        
        --]]
        if filter  then 
           -- print("filter flag on")
            if  not  filter_map[rec_typ]   then 
           --     print("this will be skip")
               goto continue_loop
            end 
         
        
        end 


        if rec_typ == REC_PTR then 
            --[[
            local test_num,head_num,site_num,test_flg,parm_flg,result,
                test_txt,alarm_id,opt_flag,res_scal,llm_scal,hlm_scal,
                lo_limit,hi_limit,units,c_resfmt,c_llmfmt,c_hlmfmt,
                lo_spec,hi_spec
                = stdf_read_ptr(endian,bytes)
            --]]
              -- print("PTR " .. string.format("%d %d %d %d %d %f %s",test_num,head_num,site_num,test_flg,parm_flag,result,
          --      test_txt))
            t = stdf_read_ptr(endian,bytes)
            --rec_result = t
            
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                test_num = t[1],
                head_num = t[2],
                site_num = t[3],
                test_flg  = t[4],
                parm_flg = t[5],
                result   = t[6],
                test_txt = t[7],
                alarm_id = t[8],
                opt_flag = t[9],
                res_scal = t[10],
                llm_scal = t[11],
                hlm_scal = t[12],
                lo_limit =t[13],
                hi_limit = t[14],
                units    = t[15],
                c_resfmt = t[16],
                c_llmfmt = t[17],
                c_hlmfmt = t[18],
                lo_spec = t[19],
                hi_spec = t[20],
            }
            
            --[[
            print("PTR " .. string.format("%d %d %d %d %d %f %s",test_num,head_num,site_num,test_flg,parm_flag,result,
                test_txt))
            print("parse so far " .. curr_size .. " rec size " .. data_len)
            --]]
            --[[
            local alarm_id
            if data_len > curr_size then 
                alarm_id,next_pos = unpack("Bc0",bytes,next_pos)
               -- print("got alarm id " .. alarm_id)
                -- got optional data to parse 
                rec_result["alarm_id"] = alarm_id
                curr_size = curr_size + 1 + string.len(alarm_id)
            end
            if data_len > curr_size then 
                local remain = data_len - curr_size 
                
                if remain >= 12 then 
                    local opt_flag,res_scal,llm_scal,hlm_scal,lo_limit,hi_limit,next_pos = unpack( PTR_OPT_FMT,bytes,curr_size+1)
                    --print(string.format("%d, %d %d %d %f %f",opt_flag,res_scal,llm_scal,hlm_scal,lo_limit,hi_limit))
                    curr_size = curr_size + 12
                    rec_result["opt_flag"] = opt_flag
                    rec_result["res_scal"] = res_scal
                    rec_result["llm_scal"] = llm_scal
                    rec_result["hlm_scal"] = hlm_scal
                    rec_result["lo_limit"] = lo_limit
                    rec_result["hi_limit"] = hi_limit
                    local s = ""
                    if next_pos < data_len then 
                         s, next_pos = unpack("Bc0",bytes,next_pos) 
                        rec_result["units"] = s
                    end
                    if next_pos < data_len then 
                         s, next_pos = unpack("Bc0",bytes,next_pos) 
                        rec_result["c_resfmt"] = s
                    end
                    if next_pos < data_len then 
                         s, next_pos = unpack("Bc0",bytes,next_pos) 
                        rec_result["c_llmfmt"] = s
                    end
                    if next_pos < data_len then 
                         s, next_pos = unpack("Bc0",bytes,next_pos) 
                        rec_result["c_hlmfmt"] = s
                    end
                    if next_pos < data_len then 
                         s, next_pos = unpack(R4,bytes,next_pos) 
                        rec_result["lo_spec"] = s
                    end
                    if next_pos < data_len then 
                         s, next_pos = unpack(R4,bytes,next_pos) 
                        rec_result["hi_spec"] = s
                    end
                end 
            end
            --]]
            --[[
            
                --]]
        elseif rec_typ == REC_MPR then 
             t = stdf_read_mpr(endian,bytes)
            -- rec_result = t
            --print("MPR" .. table.concat(t,","))
            --print("MPR " .. dump(t) )
            
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                
                test_num = t[1],
                head_num = t[2],
                site_num = t[3],
                test_flg = t[4],
                parm_flg = t[5],
                rtn_icnt = t[6],
                rslt_cnt = t[7],
                rtn_stat = t[8],
                rtn_rslt = t[9],
                test_txt = t[10],
                alarm_id = t[11],
                opt_flag = t[12],
                res_scal = t[13],
                llm_scal = t[14],
                hlm_scal = t[15],
                lo_limit = t[16],
                hi_limit = t[17],
                start_in = t[18],
                incr_in = t[19],
                rtn_indx = t[20],
                units = t[21],
                units_in = t[22],
                c_resfmt = t[23],
                c_llmfmt = t[24],
                c_hlmfmt = t[25],
                lo_spec = t[26],
                hi_spec = t[27],

            }
                
        elseif rec_typ == REC_FTR then 
            t = stdf_read_ftr(endian,bytes)
            --rec_result = t
            
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                test_num = t[1],
                head_num = t[2],
                site_num = t[3],
                test_flg = t[4],
                opt_flag = t[5],
                cycl_cnt = t[6],
                rel_vadr = t[7],
                rept_cnt = t[8],
                num_fail = t[9],
                xfail_ad = t[10],
                yfail_ad = t[11],
                vect_off = t[12],
                rtn_icnt = t[13],
                pgm_icnt = t[14],
                rtn_indx = t[15],
                rtn_stat = t[16],
                pgm_indx = t[17],
                pgm_stat = t[18],
                fail_pin = t[19],
                vect_nam = t[20],
                time_set = t[21],
                op_code =  t[22],
                test_txt = t[23],
                alarm_id = t[24],
                prog_txt = t[25],
                rslt_txt = t[26],
                patg_num = t[27],
                spin_map = t[28],
            }
                
            --print("debug FTR")
            --print(dump(t))
        elseif rec_typ == REC_PIR then
            local head_num,site_num 
              head_num,site_num,pos = unpack("BB",bytes,pos)
              rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                head_num = head_num,
                site_num = site_num,
               }
        elseif rec_typ == REC_PRR then
            local head_num,site_num,part_flg,num_test,hard_bin
            head_num,site_num,part_flg,num_test,hard_bin,pos = 
                unpack( endian .. "BBB I2 I2",bytes,pos)
            t,pos = unpack_to_array(endian .. "I2 i2 i2 I4 Bc0 Bc0 Bc0",bytes,pos)
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                head_num = head_num,
                site_num = site_num,
                part_flg = part_flg,
                num_test = num_test,
                hard_bin = hard_bin,
                soft_bin = t[1],
                x_coord  = t[2],
                y_coord  = t[3],
                test_t   = t[4],
                part_id  = t[5],
                part_txt = t[6],
                part_fix = t[7],
               }
        elseif rec_typ == REC_DTR then
            local text_dat 
            text_dat,pos = unpack("Bc0",bytes,pos)
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                text_dat = text_dat,
               }
        elseif rec_typ == REC_BPS then 
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
            }
             if data_len ~=0 then 
                rec_result['seq_name'],pos = unpack("Bc0",bytes,pos)
             end 
        elseif rec_typ == REC_EPS then
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
            }
        elseif rec_typ == REC_GDR then 
            local fld_cnt
            fld_cnt,pos = unpack(endian .. "I2",bytes,pos)
            local gen_data = {}
            for i = 1,fld_cnt do 
                local dtype
                dtype,pos = unpack("B",bytes,pos)
                if dtype == 0 then 

                elseif dtype == 1 then 
                    v,pos = unpack("B",bytes,pos)
                elseif dtype == 2 then 
                    v,pos = unpack(endian .. "I2",bytes,pos)
                elseif dtype == 3 then 
                    v,pos = unpack(endian .. "I4",bytes,pos)
                elseif dtype == 4 then 
                    v,pos = unpack(endian .. "c",bytes,pos) 
                elseif dtype == 5 then 
                    v,pos = unpack(endian .. "i2",bytes,pos)
                elseif dtype == 6 then 
                    v,pos = unpack(endian .. "i4",bytes,pos)
                elseif dtype == 7 then 
                    v,pos = unpack(endian .. "f",bytes,pos)
                elseif dtype == 8 then 
                    v,pos = unpack(endian .. "d",bytes,pos)
                elseif dtype == 10 then 
                    v,pos = unpack(endian .. "Bc0",bytes,pos)
                elseif (dtype == 11) or (dtype == 12) then 
                --    v,pos = unpack("B c0",bytes,pos)
                --elseif dtype == 12 then 
                    local fmt = "I2" 
                    local size = 8   -- each element is bit  
                    if dtype == 11 then 
                        fmt = "B" 
                        size = 1
                    end 
                    len,pos = unpack(endian .. fmt,bytes,pos)
                    -- len is length in 'bits' 
                    -- convert to 'bytes'
                    --print(string.format("unpack len of byte string %d",len))
                    local len_byte = math.floor(len/size) 
                    if (len % size) ~= 0 then 
                        len_byte = len_byte + 1
                    end
                    --print(string.format("length of byte string %d",len_byte))
                    v = string.sub(bytes,pos,pos+len_byte)
                    pos = pos + len_byte
                elseif dtype == 13 then 
                    v,pos = unpack("B",bytes,pos)
                else 
                    error(string.format("GEN_DATA wrong type %d",dtype))
                end 
                gen_data[i] = { type = dtype, value = v}

            end 
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                fld_cnt = fld_cnt,
                gen_data = gen_data,
            }
        elseif rec_typ == REC_MIR then 
            local setup_t,start_t,stat_num,mode_cod,
                rtst_cod,prot_cod,burn_tim,cmod_cod,lot_id,
                part_typ,node_nam,tstr_typ,job_nam

            setup_t,start_t,stat_num,mode_cod,
                rtst_cod,prot_cod,burn_tim,cmod_cod,lot_id,
                part_typ,node_nam,tstr_typ,job_nam,pos = unpack(MIR_FIXED_FMT,bytes,pos)
            --print("MIR " .. string.format("%d %d %d %d %d %d %d %c %s %s %s %s %s\n",setup_t,start_t,stat_num,mode_cod,
             --   rtst_cod,prot_cod,burn_tim,cmod_cod,lot_id,
              --  part_typ,node_nam,tstr_typ,job_nam))
            --[[
            local opt_fmt = string.("Bc0",25)
            local opt_data_array,pos = unpack_to_array( endian .. opt_fmt)
            print("MIR OPT " .. table.concat(opt_data_array,","))
            --]]
           
            --print("MIR OPT " .. table.concat(opt_data_array,",")) 
            mode_cod = string.char(mode_cod)
            rtst_cod = string.char(rtst_cod)
            prot_cod = string.char(prot_cod)
            cmod_cod = string.char(cmod_cod)
            if mode_cod == ' ' then mode_cod = nil end 
            if rtst_cod == ' ' then rtst_cod = nil end 
            if prot_cod == ' ' then prot_cod = nil end 
            if cmod_cod == ' ' then cmod_cod = nil end 
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                setup_t = setup_t,
                start_t = start_t,
                stat_num = stat_num,
                mode_cod = mode_cod,
                rtst_cod = rtst_cod,
                prot_cod = prot_cod,
                burn_tim = burn_tim,
                cmod_cod = cmod_cod,
                lot_id  = lot_id,
                part_typ = part_typ,
                node_nam = node_nam,
                tstr_typ = tstr_typ,
                job_nam = job_nam,
                
                --body = bytes,
            }
            local keys = {
            "job_rev", "sblot_id","oper_nam","exec_typ","exec_ver",
            "test_cod","tst_temp","user_txt","aux_file","pkg_typ",
            "famly_id","date_cod","facil_id","floor_id","proc_id",
            "oper_frq","spec_nam","spec_ver","flow_id","setup_id",
            "dsgn_rev","eng_id","rom_cod","serl_num","supr_nam"
            }
            local i = 1
            while true do 
                local s
                if pos >= data_len then 
                    break 
                end
                s,pos = unpack("Bc0",bytes,pos)
                --print("got string " .. s )
                
                local field_name = keys[i]
                rec_result[field_name] = s
                i = i + 1
            end
        
        elseif rec_typ == REC_SDR then 
            local head_num,site_grp,site_cnt
            head_num,site_grp,site_cnt,pos = unpack("BBB",bytes,pos)
            local site_num = {}
            --site_num,pos = unpack( string.rep("B",site_cnt), pos)
            for i = 1,site_cnt do
                site_num[i],pos = unpack("B",bytes,pos)
            end
            
            local keys = { 
            "hand_typ","hand_id","card_typ","card_id",
            "load_typ","load_id","dib_typ","dib_id","cabl_typ",
            "cabl_id","cont_typ","cont_id","lasr_typ","lasr_id",
            "extr_typ","extr_id"
            }
            --local opt_table = unpack_to_array(endian .. string.rep("Bc0",16),bytes,pos)
            --print(table.concat(opt_table,","))
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                head_num = head_num,
                site_grp = site_grp,
                site_cnt = site_cnt,
                site_num = site_num,
            }
            local i = 1
            while true do 
                local s
                if pos >= data_len then 
                    break 
                end
                s,pos = unpack("Bc0",bytes,pos)
                --print("got string " .. s )
                
                local field_name = keys[i]
                rec_result[field_name] = s
                i = i + 1
            end
        elseif rec_typ == REC_RDR then 
            local num_bins
            num_bins, pos = unpack(endian .. "I2",bytes,pos)
            local rtst_bin
            for i=1,num_bins do 
                rtst_bin[i],pos = unpack(endian .. "I2",bytes,pos)
            end 
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                num_bins = num_bins,
                rtst_bin = rtst_bin
            }
        elseif rec_typ == REC_ATR then
            local mod_tim,cmd_line 
            mod_tim,cmd_line,pos = unpack(endian .. "I4 Bc0",bytes)
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                mod_tim = mod_tim,
                cmd_line = cmd_line,
            }
        
        elseif rec_typ == REC_WIR then
            local head_num,site_grp,start_t,wafer_id
            head_num,pos = unpack("B",bytes)
            t,pos = unpack_to_array(endian .. "B I4 Bc0",bytes,pos)
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                head_num = head_num,
                site_grp = t[1],
                start_t  = t[2],
                wafer_id = t[3],
            }
        elseif rec_typ == REC_WRR then 
            local head_num,site_grp,finish_t,part_cnt
            head_num,site_grp,finish_t,part_cnt,pos = 
                unpack(endian .. "BB I4 I4",bytes,pos)

             t,pos = unpack_to_array(endian .. "I4 I4 I4 I4 Bc0 Bc0 Bc0 Bc0 Bc0 Bc0",bytes,pos)
            local keys = {
                'rtst_cnt', 'abrt_cnt','good_cnt',
                'func_cnt', 'wafer_id','fabwf_id',
                'frame_id','mask_id','usr_desc',
                'exc_desc'

            }
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                head_num = head_num,
                site_grp = site_grp,
                finish_t = finish_t,
                part_cnt = part_cnt,

            }
            for i,k in ipairs(keys) do 
                rec_result[k] = t[i]
            end
        elseif rec_typ == REC_PCR then 
            local head_num,site_num,part_cnt
            head_num,site_num,part_cnt,pos = unpack(endian .. "BB I4",bytes,pos)
            local rtst_cnt,abrt_cnt,good_cnt,func_cnt
            local fmt = endian .. "I4"
            if pos < data_len then 
                rtst_cnt,pos = unpack(fmt,bytes,pos )
            end 
            if pos < data_len then 
                abrt_cnt,pos = unpack(fmt,bytes,pos)
            end 
            if pos < data_len then 
                good_cnt,pos = unpack(fmt,bytes,pos) 
            end 
            if pos < data_len then 
                func_cnt = unpack(fmt,bytes,pos)
            end 
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                head_num = head_num,
                site_num = site_num,
                part_cnt = part_cnt,
                rtst_cnt = rtst_cnt,
                abrt_cnt = abrt_cnt,
                good_cnt = good_cnt,
                func_cnt = func_cnt,
            }
        elseif rec_typ == REC_PGR then 
             t,pos  = unpack_to_array(endian .. "I2 Bc0 I2",bytes,pos)
            local pmr_indx
            if t[3] ~= nil then 
                if pos < data_len then 
                    pmr_indx = {}
                    for i=1,t[3] do 
                        pmr_indx[i],pos = unpack(endian .. "I2",bytes,pos)
                    end 

                end  
            end 
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                grp_indx = t[1],
                grp_nam = t[2],
                indx_cnt = t[3],
                pmr_indx = pmr_indx,
            }
        elseif rec_typ == REC_PMR then 
             t,pos = unpack_to_array(endian .. "I2 I2 Bc0 Bc0 Bc0 BB",bytes,pos)
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                pmr_indx = t[1],
                chan_typ = t[2],
                chan_nam = t[3],
                phy_nam = t[4],
                log_nam = t[5],
                head_num = t[6],
                site_num = t[7],
            }
        elseif rec_typ == REC_PLR then 
            local grp_cnt
            grp_cnt,pos = unpack(endian .. "I2",bytes,pos)
            -- grp_cnt must be greater than zero 
            local u2_arrfmt = endian .. string.rep(endian .. "I2",grp_cnt)
            local cn_arrfmt = string.rep("Bc0",grp_cnt)
            local c1_arrfmt = string.rep("B",grp_cnt)
            local grp_indx,grp_mode,grp_radx
            local pgm_char,rtn_char,pgm_chal,rtn_chal
            grp_indx, pos = unpack_to_array(u2_arrfmt,bytes,pos)
            if pos < data_len then 
                grp_mode, pos = unpack_to_array(u2_arrfmt,bytes,pos)
            end
            if pos < data_len then 
                grp_radx, pos = unpack_to_array(c1_arrfmt,bytes,pos)
            end
            if pos < data_len then 
                pgm_char, pos = unpack_to_array(cn_arrfmt,bytes,pos)
            end
            if pos < data_len then 
                rtn_char, pos = unpack_to_array(cn_arrfmt,bytes,pos)
            end
            if pos < data_len then 
                pgm_chal, pos = unpack_to_array(cn_arrfmt,bytes,pos)
            end
            if pos < data_len then 
                rtn_chal, pos = unpack_to_array(cn_arrfmt,bytes,pos)
            end
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                grp_cnt = grp_cnt,
                grp_indx = grp_indx,
                grp_mode = grp_mode,
                grp_radx = grp_indx,
                pgm_char = pgm_char,
                rtn_char = rtn_char,
                pgm_chal = pgm_chal,
                rtn_chal = rtl_chal,

            }
        elseif rec_typ == REC_TSR then 
             t,pos = unpack_to_array(endian .. "BBB I4 I4 I4 I4 Bc0 Bc0 Bc0 B fffff",bytes,pos)
            local opt_flag = t[11]
            
            if opt_flag ~= nil then 
                --print(string.format("opg flat %X",opt_flag))
                if (opt_flag & 0x04) ~=0 then 
                    t[12] = nil
                end 
                if (opt_flag & 0x01) ~= 0 then 
                    t[13] = nil 
                end 
                if (opt_flag & 0x02) ~= 0 then 
                    t[14] = nil 
                end 
                if (opt_flag & 0x10) ~= 0 then 
                    t[15] = nil
                end 
                if (opt_flag & 0x20) ~= 0 then 
                    t[16] = nil
                end 
            end 
            --if t[3] == ' ' then 
            --    t[3] = nil
            --end 
            t[3] = string.char(t[3])
            local maxu4 = 0xFFFFFFFF 
            for i=5,7 do 
                if t[i] == maxu4 then 
                    t[i] = nil 
                end 
            end 
            local fields = {
                'head_num','site_num','test_typ',
                'test_num','exec_cnt','fail_cnt',
                'alrm_cnt','test_nam','seq_name',
                'test_lbl','opt_flag','test_tim',
                'test_min','test_max','tst_sums',
                'tst_sqrs'
            }
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
            }
            for i=1,#fields do 
                rec_result[ fields[i]] = t[i] 
            end 
                
        elseif rec_typ == REC_WCR then
             t,pos = unpack_to_array(endian .. "fff BB i2 i2 BB",bytes,pos)
            local wf_flat = t[5] and string.char(t[5])
            local pos_x   = t[8] and string.char(t[8])
            local pos_y   = t[9] and string.char(t[9])
            
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                wafr_siz = t[1],
                die_ht   = t[2],
                die_wid  = t[3],
                wf_units = t[4],
                wf_flat  = wf_flat,
                center_x = t[6],
                center_y = t[7],
                pos_x    = pos_x,
                pos_y    = pos_y,
            }
        elseif rec_typ == REC_HBR or rec_typ == REC_SBR then 
            local head_num,site_num,hbin_num,hbin_cnt
             head_num,site_num,hbin_num,hbin_cnt,pos = unpack(endian .. "BB I2I4",bytes,pos)
            local hbin_pf,hbin_nam
            
            if pos < data_len then 
                hbin_pf,pos = unpack("B",bytes,pos)
            end 
            
            if pos < data_len then 
                hbin_nam = unpack("Bc0",bytes,pos)
            end 
            if hbin_pf ~= nil then 
                hbin_pf = string.char(hbin_pf)
            end
            if rec_typ == REC_HBR then 
                rec_result = {
                    rec_typ = rec_typ,
                    rec_len = rec_len,
                    head_num = head_num,
                    site_num = site_num,
                    hbin_num = hbin_num,
                    hbin_cnt = hbin_cnt,
                    hbin_pf  = hbin_pf,
                    hbin_nam = hbin_nam,
                }
            else 
                rec_result = {
                    rec_typ = rec_typ,
                    rec_len = rec_len,
                    head_num = head_num,
                    site_num = site_num,
                    sbin_num = hbin_num,
                    sbin_cnt = hbin_cnt,
                    sbin_pf  = hbin_pf,
                    sbin_nam = hbin_nam,
                }
            end 
        elseif rec_typ == REC_MRR then
            local finish_t
            finish_t,pos = unpack(endian .. "I4",bytes,pos)
            local dispo_cod,usr_desc,exc_desc
            if pos < data_len then 
                disp_cod,pos = unpack("B",bytes,pos)
            end 
            
            if pos < data_len then
                usr_desc ,pos= unpack("Bc0",bytes,pos)
            end        
            if pos < data_len then
                exc_desc ,pos= unpack("Bc0",bytes,pos)
            end
            if disp_cod ~= nil then 
                disp_cod = string.char(disp_cod)
            end
            rec_result = {
                rec_typ = rec_typ,
                rec_len = data_len,
                finish_t = finish_t,
                disp_cod = disp_cod,
                usr_desc = usr_desc,
                exc_desc = exc_desc,
            }
        else 
        
           -- f:seek("cur",data_len)
           --print ("im here")
            rec_result = {
                rec_typ = rec_typ, 
                rec_len = data_len,
                rec_body    = bytes,
            }
        end
        coroutine.yield(rec_result)
        ::continue_loop::
    end

    end)
    
    return co 
    
      
    --[[
    for typ,count in pairs(rec_count) do 
        local t,s = unpack("BB",typ)
        print("key " ..  t .. "," .. s .. " , count " .. count)

    end
    --]]
end 


function dump(o)
   if type(o) == 'table' then
      local s = '{ '
      for k,v in pairs(o) do
         if type(k) ~= 'number' then k = '"'..k..'"' end
         s = s .. '['..k..'] = ' .. dump(v) .. ','
      end
      return s .. '} '
   else
      return tostring(o)
   end
end



function Stdf.stdf_iter_from_file (a,opts)
   
    local co =  record_iterator(a,opts)
    return function() 
        local code,res = coroutine.resume(co)
        if not code then
       	   
           --print("something wonrg " .. res)
           error(res)
        end
        return res
    end
    
    --[[
    return coroutine.wrap( function() 
         record_iterator(a) end )
      --]]
end 
 
Stdf.REC_ATR = REC_ATR
Stdf.REC_FAR = REC_FAR
Stdf.REC_MIR = REC_MIR
Stdf.REC_SDR = REC_SDR
Stdf.REC_WCR = REC_WCR
Stdf.REC_WIR = REC_WIR
Stdf.REC_WRR = REC_WRR
Stdf.REC_HBR = REC_HBR
Stdf.REC_SBR = REC_SBR
Stdf.REC_PIR = REC_PIR
Stdf.REC_PRR = REC_PRR
Stdf.REC_MPR = REC_MPR 
Stdf.REC_PTR = REC_PTR
Stdf.REC_FTR = REC_FTR
Stdf.REC_DTR = REC_DTR
Stdf.REC_WIR = REC_WIR
Stdf.REC_FAR = REC_FAR
Stdf.REC_MRR = REC_MRR
Stdf.REC_PCR = REC_PCR
Stdf.REC_PLR = REC_PLR
Stdf.REC_TSR = REC_TSR
Stdf.REC_PGR = REC_PGR
Stdf.REC_PMR = REC_PMR
Stdf.REC_GDR = REC_GDR
Stdf.REC_BPS = REC_BPS
Stdf.REC_EPS = REC_EPS
Stdf.REC_RDR = REC_RDR

Stdf.REC_NAMES = readOnly (REC_NAMES)

return Stdf
    
--[[

/******************************************************************************
* Copyright (C) 2025 Nyan.  All rights reserved.
*
* Permission is hereby granted, free of charge, to any person obtaining
* a copy of this software and associated documentation files (the
* "Software"), to deal in the Software without restriction, including
* without limitation the rights to use, copy, modify, merge, publish,
* distribute, sublicense, and/or sell copies of the Software, and to
* permit persons to whom the Software is furnished to do so, subject to
* the following conditions:
*
* The above copyright notice and this permission notice shall be
* included in all copies or substantial portions of the Software.
*
* THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
* EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF
* MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.
* IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY
* CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT,
* TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE
* SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
******************************************************************************/


--]]

