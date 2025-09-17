/*
** {======================================================
** Library for packing/unpacking structures.
** $Id: struct.c,v 1.8 2018/05/16 11:00:23 roberto Exp $
** See Copyright Notice at the end of this file
** =======================================================
*/
/*
** Valid formats:
** > - big endian
** < - little endian
** ![num] - alignment
** x - pading
** b/B - signed/unsigned byte
** h/H - signed/unsigned short
** l/L - signed/unsigned long
** T   - size_t
** i/In - signed/unsigned integer with size 'n' (default is size of int)
** cn - sequence of 'n' chars (from/to a string); when packing, n==0 means
        the whole string; when unpacking, n==0 means use the previous
        read number as the string length
** s - zero-terminated string
** f - float
** d - double
** ' ' - ignored
*/


#include <ctype.h>
#include <limits.h>
#include <stddef.h>
#include <string.h>
#include <stdint.h>

#include "lua.h"
#include "lauxlib.h"


#if (LUA_VERSION_NUM >= 502)

#define luaL_register(L,n,f)	luaL_newlib(L,f)

#endif

#if LUA_VERSION_NUM >= 503
    // Lua 5.3 and later: integers are a real subtype
    #define push_int(L, n) lua_pushinteger(L, (lua_Integer)(n))
    #define LUA_INT   lua_Integer
#else
    // Lua 5.1 / 5.2: no lua_pushinteger, use lua_pushnumber
    #define push_int(L, n) lua_pushnumber(L, (lua_Number)(n))
    #define LUA_INT   lua_Number
#endif
/* basic integer type */
#if !defined(STRUCT_INT)
#define STRUCT_INT	long
#endif

typedef STRUCT_INT Inttype;

/* corresponding unsigned version */
typedef unsigned STRUCT_INT Uinttype;


/* maximum size (in bytes) for integral types */
#define MAXINTSIZE	32

/* is 'x' a power of 2? */
#define isp2(x)		((x) > 0 && ((x) & ((x) - 1)) == 0)

/* dummy structure to get alignment requirements */
struct cD {
  char c;
  double d;
};

///typedef unsigned long u32;
typedef uint32_t  u32;
typedef uint8_t   u8;
typedef uint16_t u16;

/* Read 16-bit unsigned integer (little endian) */
static u16 read_u16le(const unsigned char *data)
{
    return  (u16)data[0] |
           ((u16)data[1] << 8);
}

/* Read 16-bit unsigned integer (big endian) */
static u16 read_u16be(const unsigned char *data)
{
    return ((u16)data[0] << 8) |
            (u16)data[1];
}

static int16_t read_i16le(const unsigned char *data)
{
    return  (int16_t)data[0] |
           ((int16_t)data[1] << 8);
}

/* Read 16-bit unsigned integer (big endian) */
static int16_t read_i16be(const unsigned char *data)
{
    return ((int16_t)data[0] << 8) |
            (int16_t)data[1];
}
static u32 read_u32le(const unsigned char *data)
{
    return  ((u32)data[0])       |
           (((u32)data[1]) << 8) |
           (((u32)data[2]) << 16)|
           (((u32)data[3]) << 24);
}

static u32 read_u32be(const unsigned char *data)
{
    return (((u32)data[0]) << 24)|
           (((u32)data[1]) << 16)|
           (((u32)data[2]) << 8) |
            ((u32)data[3]);
}

static int32_t read_i32le(const unsigned char *data)
{
    return  ((int32_t)data[0])       |
           (((int32_t)data[1]) << 8) |
           (((int32_t)data[2]) << 16)|
           (((int32_t)data[3]) << 24);
}

static int32_t read_i32be(const unsigned char *data)
{
    return (((int32_t)data[0]) << 24)|
           (((int32_t)data[1]) << 16)|
           (((int32_t)data[2]) << 8) |
            ((int32_t)data[3]);
}
#define PADDING		(sizeof(struct cD) - sizeof(double))
#define MAXALIGN  	(PADDING > sizeof(int) ? PADDING : sizeof(int))

#ifndef _bswap_16
# define _bswap_16(x) \
	x = ((((x) & 0xff00) >> 8) | \
	     (((x) & 0x00ff) << 8))
#endif

#ifndef _bswap_32
# define _bswap_32(x) \
	x = ((((x) & 0xff000000) >> 24) | \
	     (((x) & 0x00ff0000) >>  8) | \
	     (((x) & 0x0000ff00) <<  8) | \
	     (((x) & 0x000000ff) << 24))
#endif

/* endian options */
#define BIG	0
#define LITTLE	1


static union {
  int dummy;
  char endian;
} const native = {1};


typedef struct Header {
  int endian;
  int align;
} Header;


static int getnum (const char **fmt, int df) {
  if (!isdigit(**fmt))  /* no number? */
    return df;  /* return default value */
  else {
    int a = 0;
    do {
      a = a*10 + *((*fmt)++) - '0';
    } while (isdigit(**fmt));
    return a;
  }
}


#define defaultoptions(h)	((h)->endian = native.endian, (h)->align = 1)



static size_t optsize (lua_State *L, char opt, const char **fmt) {
  switch (opt) {
    case 'B': case 'b': return sizeof(char);
    case 'H': case 'h': return sizeof(short);
    case 'L': case 'l': return sizeof(long);
    case 'T': return sizeof(size_t);
    case 'f':  return sizeof(float);
    case 'd':  return sizeof(double);
    case 'x': return 1;
    case 'c': return getnum(fmt, 1);
    case 'i': case 'I': {
      int sz = getnum(fmt, sizeof(int));
      if (sz > MAXINTSIZE)
        luaL_error(L, "integral size %d is larger than limit of %d",
                       sz, MAXINTSIZE);
      return sz;
    }
    default: return 0;  /* other cases do not need alignment */
  }
}


/*
** return number of bytes needed to align an element of size 'size'
** at current position 'len'
*/
static int gettoalign (size_t len, Header *h, int opt, size_t size) {
  if (size == 0 || opt == 'c') return 0;
  if (size > (size_t)h->align)
    size = h->align;  /* respect max. alignment */
  return (size - (len & (size - 1))) & (size - 1);
}


/*
** options to control endianess and alignment
*/
static void controloptions (lua_State *L, int opt, const char **fmt,
                            Header *h) {
  switch (opt) {
    case  ' ': return;  /* ignore white spaces */
    case '>': h->endian = BIG; return;
    case '<': h->endian = LITTLE; return;
    case '!': {
      int a = getnum(fmt, MAXALIGN);
      if (!isp2(a))
        luaL_error(L, "alignment %d is not a power of 2", a);
      h->align = a;
      return;
    }
    default: {
      const char *msg = lua_pushfstring(L, "invalid format option '%c'", opt);
      luaL_argerror(L, 1, msg);
    }
  }
}


static void putinteger (lua_State *L, luaL_Buffer *b, int arg, int endian,
                        int size) {
  lua_Number n = luaL_checknumber(L, arg);
  Uinttype value;
  char buff[MAXINTSIZE];
  if (n < 0)
    value = (Uinttype)(Inttype)n;
  else
    value = (Uinttype)n;
  if (endian == LITTLE) {
    int i;
    for (i = 0; i < size; i++) {
      buff[i] = (value & 0xff);
      value >>= 8;
    }
  }
  else {
    int i;
    for (i = size - 1; i >= 0; i--) {
      buff[i] = (value & 0xff);
      value >>= 8;
    }
  }
  luaL_addlstring(b, buff, size);
}


static void correctbytes (char *b, int size, int endian) {
  if (endian != native.endian) {
    int i = 0;
    while (i < --size) {
      char temp = b[i];
      b[i++] = b[size];
      b[size] = temp;
    }
  }
}


static int b_pack (lua_State *L) {
  luaL_Buffer b;
  const char *fmt = luaL_checkstring(L, 1);
  Header h;
  int arg = 2;
  size_t totalsize = 0;
  defaultoptions(&h);
  lua_pushnil(L);  /* mark to separate arguments from string buffer */
  luaL_buffinit(L, &b);
  while (*fmt != '\0') {
    int opt = *fmt++;
    size_t size = optsize(L, opt, &fmt);
    int toalign = gettoalign(totalsize, &h, opt, size);
    totalsize += toalign;
    while (toalign-- > 0) luaL_addchar(&b, '\0');
    switch (opt) {
      case 'b': case 'B': case 'h': case 'H':
      case 'l': case 'L': case 'T': case 'i': case 'I': {  /* integer types */
        putinteger(L, &b, arg++, h.endian, size);
        break;
      }
      case 'x': {
        luaL_addchar(&b, '\0');
        break;
      }
      case 'f': {
        float f = (float)luaL_checknumber(L, arg++);
        correctbytes((char *)&f, size, h.endian);
        luaL_addlstring(&b, (char *)&f, size);
        break;
      }
      case 'd': {
        double d = luaL_checknumber(L, arg++);
        correctbytes((char *)&d, size, h.endian);
        luaL_addlstring(&b, (char *)&d, size);
        break;
      }
      case 'c': case 's': {
        size_t l;
        const char *s = luaL_checklstring(L, arg++, &l);
        if (size == 0) size = l;
        luaL_argcheck(L, l >= (size_t)size, arg, "string too short");
        luaL_addlstring(&b, s, size);
        if (opt == 's') {
          luaL_addchar(&b, '\0');  /* add zero at the end */
          size++;
        }
        break;
      }
      default: controloptions(L, opt, &fmt, &h);
    }
    totalsize += size;
  }
  luaL_pushresult(&b);
  return 1;
}


static LUA_INT getinteger (const char *buff, int endian,
                        int issigned, int size) {
  Uinttype l = 0;
  int i;
  if (endian == BIG) {
    for (i = 0; i < size; i++) {
      l <<= 8;
      l |= (Uinttype)(unsigned char)buff[i];
    }
  }
  else {
    for (i = size - 1; i >= 0; i--) {
      l <<= 8;
      l |= (Uinttype)(unsigned char)buff[i];
    }
  }
  if (!issigned)
    return (LUA_INT)l;
  else {  /* signed format */
    Uinttype mask = (Uinttype)(~((Uinttype)0)) << (size*8 - 1);
    if (l & mask)  /* negative value? */
      l |= mask;  /* signal extension */
    return (LUA_INT)(Inttype)l;
  }
}


static int b_unpack_mpr(lua_State *L){
    Header h;
    size_t ld;
    const char *fmt = luaL_checkstring(L, 1);
    const char *data = luaL_checklstring(L, 2, &ld);
    size_t pos = (size_t)luaL_optinteger(L, 3, 1) - 1;
    float f;
    int n = 0; /*num of results */
    luaL_argcheck(L, pos <= ld, 3, "initial position out of string");
    defaultoptions(&h);
    switch(*fmt) {
        case '>': h.endian = BIG; break;
        case '<': h.endian = LITTLE; break;
        default: {
        const char *msg = lua_pushfstring(L, "invalid format option '%c'", *fmt);
        luaL_argerror(L, 1, msg);
        }
    }
    // ld -pos < 8 
    if(ld - pos < 8) {
        const char *msg = lua_pushfstring(L, "data string too short %d",ld);
        luaL_argerror(L, 2, msg);
    }
    luaL_checkstack(L, 2, "too many results in stack");
    lua_createtable(L, 11, 0);    /* create table on stack */

    /* test_num  */
    //lua_Number res = getinteger(data+pos,h.endian,0, 4);   
    LUA_INT res;
    if(h.endian == BIG) {
        res = (LUA_INT) read_u32be((unsigned char*)data+pos);
    }
    else {
        res = (LUA_INT) read_u32le((unsigned char*)data+pos);
    }
    pos += 4;
    n++;
    push_int(L, res);
    lua_rawseti(L,-2,n);
    /* head_num */
    // res = getinteger(data+pos,h.endian,0,1);
    res = (LUA_INT) (unsigned char) data[pos];
    pos++;
    n++;
    push_int(L, res);
    lua_rawseti(L,-2,n);
    /* site_num  */
    //res = getinteger(data+pos,h.endian,0,1);
    res = (LUA_INT) (unsigned char) data[pos];
    pos++;
    n++;
    push_int(L, res);
    lua_rawseti(L,-2,n);
    /* test_flg */
    //res = getinteger(data+pos,h.endian,0,1);
    res = (LUA_INT) (unsigned char) data[pos];
    pos++;
    n++;
    push_int(L, res);
    lua_rawseti(L,-2,n);
    /* parm_flg */
    //res = getinteger(data+pos,h.endian,0,1);
    res = (LUA_INT) (unsigned char) data[pos];
    pos++;
    n++;
    push_int(L, res);
    lua_rawseti(L,-2,n);
    
    if(pos >= ld) {
      goto done;
    }
    if(pos + 2 > ld ) {
      luaL_argerror(L, 2, "RTN_ICNT data string too short");
    }
    /* RTN_ICNT  */
    uint16_t rtn_icnt;
    if(h.endian == BIG)  {
      rtn_icnt = read_u16be((unsigned char*) data+pos);
    }
    else {
      rtn_icnt = read_u16le((unsigned char*) data+pos);
    }
    res = (LUA_INT) rtn_icnt;
    pos += 2;
    n++;
    push_int(L, res);
    lua_rawseti(L,-2,n);
   if(pos >= ld) {
      goto done;
    }
    if(pos + 2 > ld ) {
      luaL_argerror(L, 2, "RSLT_CNT data string too short");
    }
    /*RSLT_CNT */
    uint16_t rslt_cnt;
     if(h.endian == BIG)  {
      rslt_cnt = read_u16be((unsigned char*) data+pos);
    }
    else {
      rslt_cnt = read_u16le((unsigned char*)data+pos);
    }
    res = (LUA_INT) rslt_cnt;
    pos += 2;
    n++;
    push_int(L, res);
    lua_rawseti(L,-2,n);

    /* RTN_STAT */
    size_t len = rtn_icnt /2 + rtn_icnt % 2;
    if( len > ld - pos) {
      const char *msg = lua_pushfstring(L, "RTN_STAT data too short: expect length %d buffer length %d",len,ld -pos);
      luaL_argerror(L, 2, msg);
    }

    lua_pushlstring(L, data+pos, len);
    pos += len;
    n++;
    lua_rawseti(L,-2,n);
   
    /* RTN_RSLT */
    /* array of float */
    len = 4 * rslt_cnt;
    if( len > ld - pos) {
      const char *msg = lua_pushfstring(L, "RTN_RSLT data too short: expect length %d buffer length %d",len,ld -pos);
      luaL_argerror(L, 2, msg);
    }
    lua_createtable(L,rslt_cnt,0);
    for(int i = 0; i < rslt_cnt;i++) {
      memcpy(&f, data+pos, 4);
      correctbytes((char *)&f, sizeof(f), h.endian);
      pos += 4;
      lua_pushnumber(L,f);
      lua_rawseti(L,-2,i+1);
    }
    n++;
    lua_rawseti(L,-2,n);
    if(pos >= ld) {
      goto done;
    }
    /* TEST_TXT */
    if(pos < ld) {
        size_t len = (unsigned char)data[pos];
        /*
        luaL_argcheck(L, len <= ld - pos, 2, "data string too short");
        */
        if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "test_txt string too short: expect length %d buffer length %d",len,ld -pos-1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);
    }
    if(pos < ld) {
        /*alarm id */
        size_t len = data[pos];
         if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "alarm_id string too short: expect length %d buffer length %d",len,ld -pos -1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);
    }
    unsigned char opt_flag = 0;
    if(pos < ld) {
        /* opt flag */
        //res = getinteger(data+pos,h.endian,0,1);
        res = (LUA_INT) (unsigned char) data[pos];
        opt_flag = (unsigned char)data[pos];
        pos++;
        push_int(L, res);
        n++;
        lua_rawseti(L,-2,n);
    }
    else { 
        
        goto done;
    }
    /* res_scale */
    if(pos < ld) {
        /* sign I1 */
       // res = getinteger(data+pos,h.endian,1,1);
        res = (LUA_INT) ( char) data[pos]; 
        pos++;
        n++;
        if(! (opt_flag & 0x01)) {
            push_int(L, res);
            lua_rawseti(L,-2,n);
        }     
    }
    /* llm_scale */
    if(pos < ld) {
        /* sign I1 */
        //res = getinteger(data+pos,h.endian,1,1);
        res = (LUA_INT) ( char) data[pos];
        pos++;
        n++;
        if(! (opt_flag & 0x50)) {
            push_int(L, res);
            lua_rawseti(L,-2,n);
        }
    }
     /* hlm_scale */
    if(pos < ld) {
        /* sign I1 */
       // res = getinteger(data+pos,h.endian,1,1);
        res = (LUA_INT) ( char) data[pos];
        pos++;
        n++;
        if(!(opt_flag & 0xA0)) {
            push_int(L, res);
            lua_rawseti(L,-2,n);
        }
    }
    
    /* lo_limit */
    if(pos < ld) {
        /* float  */
        if(pos + 4 > ld ) {
          luaL_argerror(L, 2, "LO_LIMIT data string too short");
        }
        n++;
        if(! (opt_flag & 0x50)) {
            memcpy(&f, data+pos, 4);
            correctbytes((char *)&f, sizeof(f), h.endian);
            lua_pushnumber(L, f);
            lua_rawseti(L,-2,n);
        }
        pos += 4;
    }
    
     /* hi_limit */
    if(pos < ld) {
        /* float  */
        if(pos + 4 > ld ) {
          luaL_argerror(L, 2, "HI_LIMIT data string too short");
        }
        n++;
        if(! (opt_flag & 0xA0)) {
            memcpy(&f, data+pos, 4);
            correctbytes((char *)&f, sizeof(f), h.endian);
            lua_pushnumber(L, f);
            lua_rawseti(L,-2,n);
        }
        pos += 4;
    }
    
    /*start_in */
    if(pos < ld) {
        /* float  */
        if(pos + 4 > ld ) {
          luaL_argerror(L, 2, "START_IN data string too short");
        }
        n++;
        if(! (opt_flag & 0x02)) {
            memcpy(&f, data+pos, 4);
            correctbytes((char *)&f, sizeof(f), h.endian);
            
            lua_pushnumber(L, f);
            lua_rawseti(L,-2,n);
        }
        pos += 4;
    }

    /* INCR_IN */
    if(pos < ld) {
        /* float  */
        if(pos + 4 > ld ) {
          luaL_argerror(L, 2, "INCR_IN data string too short");
        }
        n++;
        if(! (opt_flag & 0x02)) {
            memcpy(&f, data+pos, 4);
            correctbytes((char *)&f, sizeof(f), h.endian);
            
            lua_pushnumber(L, f);
            lua_rawseti(L,-2,n);
        }
        pos += 4;
    }
    /* RTN_INDX */
    len = sizeof(uint16_t) * rtn_icnt;
    if( len > ld - pos) {
      const char *msg = lua_pushfstring(L, "RTN_INDX data too short: expect length %d buffer length %d",len,ld -pos);
      luaL_argerror(L, 2, msg);
    }
    lua_createtable(L,rtn_icnt,0);
    for(int i = 0; i < rtn_icnt;i++) {
      if(h.endian == BIG) { 
      res = (LUA_INT) read_u16be((unsigned char*) data +pos);
      }
      else {
        res = (LUA_INT) read_u16le((unsigned char*) data +pos);
      }
      pos += 2;
      push_int(L,res);
      lua_rawseti(L,-2,i+1);
    }
    n++;
    lua_rawseti(L,-2,n);

     /* units */
    if(pos < ld) {
        size_t len = data[pos];
        if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "units string too short: expect length %d buffer length %d",len,ld -pos -1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);
    }

    /* units_in */
     if(pos < ld) {
        size_t len = data[pos];
        if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "units_in string too short: expect length %d buffer length %d",len,ld -pos -1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);
    }

    /* c_resfmt */
    if(pos < ld) {
        size_t len = data[pos];
        if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "c_resfmt string too short: expect length %d buffer length %d",len,ld -pos-1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);
    }
    /* c_llmfmt */
    if(pos < ld) {
        size_t len = data[pos];
        if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "c_llmfmt string too short: expect length %d buffer length %d",len,ld -pos-1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);
    }
    
    /* c_hlmfmt */
    if(pos < ld) {
        size_t len = data[pos];
         if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "c_hlmfmt string too short: expect length %d buffer length %d",len,ld -pos -1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);
    }
    
    /* lo_spec */
     if(pos < ld) {
        /* float  */
        if(pos + 4 > ld ) {
          luaL_argerror(L, 2, "LO_SPEC data string too short");
        }
        n++;
        if(! (opt_flag & 0x04)) {
            memcpy(&f, data+pos, 4);
            correctbytes((char *)&f, sizeof(f), h.endian);
            lua_pushnumber(L, f);
            lua_rawseti(L,-2,n);
        }
        pos += 4;
    }
    
    /* hi_spec */
     if(pos < ld) {
        /* float  */
        if(pos + 4 > ld ) {
          luaL_argerror(L, 2, "HI_SPEC data string too short");
        }
        n++;
        if(! (opt_flag & 0x08)) {
            memcpy(&f, data+pos, 4);
            correctbytes((char *)&f, sizeof(f), h.endian);
            lua_pushnumber(L, f);
            lua_rawseti(L,-2,n);
        }
        pos += 4;
    }
    done:
    lua_pushinteger(L, pos + 1);  

    return 2;
}

static int b_unpack_ftr(lua_State *L){
    Header h;
    size_t ld;
    const char *fmt = luaL_checkstring(L, 1);
    const char *data = luaL_checklstring(L, 2, &ld);
    size_t pos = (size_t)luaL_optinteger(L, 3, 1) - 1;
    
    int n = 0; /*num of results */
    luaL_argcheck(L, pos <= ld, 3, "initial position out of string");
    defaultoptions(&h);
    switch(*fmt) {
        case '>': h.endian = BIG; break;
        case '<': h.endian = LITTLE; break;
        default: {
        const char *msg = lua_pushfstring(L, "invalid format option '%c'", *fmt);
        luaL_argerror(L, 1, msg);
        }
    }
    if(ld - pos < 7) {
        const char *msg = lua_pushfstring(L, "data string too short %d",ld);
        luaL_argerror(L, 2, msg);
    }
    luaL_checkstack(L, 2, "too many results in stack");
    lua_createtable(L, 22, 0);    /* create table on stack */

    /* test_num  */
    //lua_Number res = getinteger(data+pos,h.endian,0, 4);   
    LUA_INT res;
    if(h.endian == BIG) {
        res = (LUA_INT) read_u32be((unsigned char*)data+pos);
    }
    else {
        res = (LUA_INT) read_u32le((unsigned char*)data+pos);
    }
    pos += 4;
    n++;
    push_int(L, res);
    lua_rawseti(L,-2,n);
    /* head_num */
    // res = getinteger(data+pos,h.endian,0,1);
    res = (LUA_INT) (unsigned char) data[pos];
    pos++;
    n++;
    push_int(L, res);
    lua_rawseti(L,-2,n);
    /* site_num  */
    //res = getinteger(data+pos,h.endian,0,1);
    res = (LUA_INT) (unsigned char) data[pos];
    pos++;
    n++;
    push_int(L, res);
    lua_rawseti(L,-2,n);
    /* test_flg */
    //res = getinteger(data+pos,h.endian,0,1);
    res = (LUA_INT) (unsigned char) data[pos];
    pos++;
    n++;
    push_int(L, res);
    lua_rawseti(L,-2,n);

    if(pos >= ld ) {
      goto done;
    }
    /* opt_flag */
    //res = getinteger(data+pos,h.endian,0,1);
    res = (LUA_INT) (unsigned char) data[pos];
    unsigned char opt_flag = (unsigned char) data[pos];
    pos++;
    n++;
    push_int(L, res);
    lua_rawseti(L,-2,n);
    
    if(pos >= ld) {
      goto done;
    }
    /* CYCL_CNT  */
    uint32_t cycl_cnt;
    // opt_flag set invalid 
    if( !(opt_flag & 0x01) ) {
      if(h.endian == BIG)  {
        cycl_cnt = read_u32be((unsigned char*) data+pos);
      }
      else {
        cycl_cnt = read_u32le((unsigned char*) data+pos);
      }
      res = (LUA_INT) cycl_cnt;
      push_int(L, res);
    } 
    else {
      lua_pushnil(L);
    }
    pos += 4;
    n++;
    lua_rawseti(L,-2,n);

   if(pos >= ld) {
      goto done;
    }
    if( pos + 4 > ld ) {
      luaL_argerror(L, 2, "REL_VADR data string too short");
    }
    /*REL_VADR */
    if( !(opt_flag & 0x02) ) {
      uint32_t rel_vadr;
      if(h.endian == BIG)  {
        rel_vadr = read_u32be((unsigned char*) data+pos);
      }
      else {
        rel_vadr = read_u32le((unsigned char*)data+pos);
      }
      res = (LUA_INT) rel_vadr;
      push_int(L, res);
    }
    else {
      lua_pushnil(L);
    }
    pos += 4;
    n++;
    
    lua_rawseti(L,-2,n);

    if(pos >= ld) {
      goto done;
    }
    if( pos + 4 > ld ) {
      luaL_argerror(L, 2, "REPT_CNT data string too short");
    }
    /* REPT_CNT */
    if( !(opt_flag & 0x04)) {
      uint32_t rept_cnt;
      if(h.endian == BIG)  {
        rept_cnt = read_u32be((unsigned char*) data+pos);
      }
      else {
        rept_cnt = read_u32le((unsigned char*)data+pos);
      }
      res = (LUA_INT) rept_cnt;
      push_int(L, res);
    } else {
      lua_pushnil(L);
    }
    pos += 4;
    n++;
    lua_rawseti(L,-2,n);


    if(pos >= ld) {
      goto done;
    }
    if( pos + 4 > ld ) {
      luaL_argerror(L, 2, "NUM_FAIL data string too short");
    }
    /* NUM_FAIL */
    if(! (opt_flag & 0x08)) {
      uint32_t num_fail;
      if(h.endian == BIG)  {
        num_fail = read_u32be((unsigned char*) data+pos);
      }
      else {
        num_fail = read_u32le((unsigned char*)data+pos);
      }
      res = (LUA_INT) num_fail;
      push_int(L, res);
    } else {
      lua_pushnil(L);
    }
    pos += 4;
    n++;
   
    lua_rawseti(L,-2,n);

    if(pos>=ld) goto done;
    if( pos + 4 > ld ) {
      luaL_argerror(L, 2, "XFAIL_AD data string too short");
    }
    /*XFAIL_AD */
    if( !(opt_flag & 0x10)) {
      int32_t xfail_ad;
      if(h.endian == BIG) {
        xfail_ad = read_i32be((unsigned char*) data +pos);
      }
      else {
        xfail_ad = read_i32le((unsigned char*) data +pos);

      }
      res = (LUA_INT) xfail_ad;
      push_int(L, res);

    } else {
      lua_pushnil(L);
    }
    pos += 4;
    n++;
    lua_rawseti(L,-2,n);

    if(pos>=ld) goto done;
    if( pos + 4 > ld ) {
      luaL_argerror(L, 2, "YFAIL_AD data string too short");
    }
    /*YFAIL_AD */
    if( !(opt_flag & 0x10)) {
      int32_t yfail_ad;
      if(h.endian == BIG) {
        yfail_ad = read_i32be((unsigned char*) data +pos);
      }
      else {
        yfail_ad = read_i32le((unsigned char*) data +pos);

      }
      res = (LUA_INT) yfail_ad;
      push_int(L, res);

    } else {
      lua_pushnil(L);
    }
    pos += 4;
    n++;
    lua_rawseti(L,-2,n);

    if(pos>=ld) goto done;
    if( pos + 2 > ld ) {
      luaL_argerror(L, 2, "VECT_OFF data string too short");
    }
     /*VECT_OFF  */
    if( !(opt_flag & 0x20)) {
      int32_t vect_off;
      if(h.endian == BIG) {
        vect_off = read_i16be((unsigned char*) data +pos);
      }
      else {
        vect_off = read_i16le((unsigned char*) data +pos);

      }
      res = (LUA_INT) vect_off;
      push_int(L, res);

    } else {
      lua_pushnil(L);
    }
    pos += 2;
    n++;
    lua_rawseti(L,-2,n);

     if(pos>=ld) goto done;
    if( pos + 2 > ld ) {
      luaL_argerror(L, 2, "RTN_ICNT data string too short");
    }
    /*RTN_ICNT */
    uint16_t rtn_icnt;
     if(h.endian == BIG) {
        rtn_icnt = read_u16be((unsigned char*) data +pos);
      }
      else {
        rtn_icnt = read_u16le((unsigned char*) data +pos);

      }
      res = (LUA_INT) rtn_icnt;
      push_int(L, res);
      pos += 2;
      n++;
      lua_rawseti(L,-2,n);


    if(pos>=ld) goto done;
    if( pos + 2 > ld ) {
      luaL_argerror(L, 2, "RTN_ICNT data string too short");
    }
    /*PGM_ICNT */
    uint16_t pgm_icnt;
     if(h.endian == BIG) {
        pgm_icnt = read_u16be((unsigned char*) data +pos);
      }
      else {
        pgm_icnt = read_u16le((unsigned char*) data +pos);

      }
      res = (LUA_INT) pgm_icnt;
      push_int(L, res);
      pos += 2;
      n++;
      lua_rawseti(L,-2,n);

    if( pos>=ld ) goto done;
     /* RTN_INDX */
    size_t len = sizeof(uint16_t) * rtn_icnt;
    if( len > ld - pos) {
      const char *msg = lua_pushfstring(L, "RTN_INDX data too short: expect length %d buffer length %d",len,ld -pos);
      luaL_argerror(L, 2, msg);
    }
    lua_createtable(L,rtn_icnt,0);
    for(int i = 0; i < rtn_icnt;i++) {
      if(h.endian == BIG) { 
      res = (LUA_INT) read_u16be((unsigned char*) data +pos);
      }
      else {
        res = (LUA_INT) read_u16le((unsigned char*) data +pos);
      }
      pos += 2;
      push_int(L,res);
      lua_rawseti(L,-2,i+1);
    }
    n++;
    lua_rawseti(L,-2,n);
    
    /* RTN_STAT */
    len = rtn_icnt /2 + rtn_icnt % 2;
    if( len > ld - pos) {
      const char *msg = lua_pushfstring(L, "RTN_STAT data too short: expect length %d buffer length %d",len,ld -pos);
      luaL_argerror(L, 2, msg);
    }

    lua_pushlstring(L, data+pos, len);
    pos += len;
    n++;
    lua_rawseti(L,-2,n);
   
    /* PGM_INDX */
   len = sizeof(uint16_t) * pgm_icnt;
    if( len > ld - pos) {
      const char *msg = lua_pushfstring(L, "PGM_INDX data too short: expect length %d buffer length %d",len,ld -pos);
      luaL_argerror(L, 2, msg);
    }
    lua_createtable(L,pgm_icnt,0);
    for(int i = 0; i < pgm_icnt;i++) {
      if(h.endian == BIG) { 
      res = (LUA_INT) read_u16be((unsigned char*) data +pos);
      }
      else {
        res = (LUA_INT) read_u16le((unsigned char*) data +pos);
      }
      pos += 2;
      push_int(L,res);
      lua_rawseti(L,-2,i+1);
    }
    n++;
    lua_rawseti(L,-2,n);
     len = pgm_icnt /2 + pgm_icnt % 2;
    if( len > ld - pos) {
      const char *msg = lua_pushfstring(L, "PGM_STAT data too short: expect length %d buffer length %d",len,ld -pos);
      luaL_argerror(L, 2, msg);
    }

    lua_pushlstring(L, data+pos, len);
    pos += len;
    n++;
    lua_rawseti(L,-2,n);

    /*FAIL PIN */
    if( pos >= ld) { goto done; }
    if(pos + 2 > ld) {
      luaL_argerror(L, 2, "FAIL_PIN data string too short");
    }
    if(h.endian == BIG) {
      len = read_u16be((unsigned char*) data +pos);
    }
    else {
      len = read_u16le((unsigned char*) data +pos);
    }
    // printf("FAIL_PIN DN %u  total length: %u, curr pos %u\n",len,ld,pos);
    pos += 2;
    len = (len / 8) + (len % 8 == 0 ? 0 : 1);
    if( len > ld - pos) {
      const char *msg = lua_pushfstring(L, "FAIL_PIN data too short: expect length %d buffer length %d",len,ld -pos);
      luaL_argerror(L, 2, msg);
    }
   // printf("FAIL_PIN len is %u total length %u, curr pos %u\n",len,ld,pos);
    lua_pushlstring(L, data+pos, len);
    pos += len;
    n++;
    lua_rawseti(L,-2,n);
   
    if(pos >= ld) {
      goto done;
    }
    
     /* VECT_NAME */
    if(pos < ld) {
        size_t len = (unsigned char)data[pos];
        /*
        luaL_argcheck(L, len <= ld - pos, 2, "data string too short");
        */
       // printf("vect_name len is %u total length %u, curr pos %u\n",len,ld,pos);
        if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "vect_name string too short: expect length %d buffer length %d",len,ld -pos-1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);
    }

     /* TIME_SET */
    if(pos < ld) {
        size_t len = (unsigned char)data[pos];
        /*
        luaL_argcheck(L, len <= ld - pos, 2, "data string too short");
        */
        if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "time_set string too short: expect length %d buffer length %d",len,ld -pos-1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);
    }

      /* OP_CODE */
    if(pos < ld) {
        size_t len = (unsigned char)data[pos];
        /*
        luaL_argcheck(L, len <= ld - pos, 2, "data string too short");
        */
        if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "op_code string too short: expect length %d buffer length %d",len,ld -pos-1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);
    }
    /* TEST_TXT */
    if(pos < ld) {
        size_t len = (unsigned char)data[pos];
        /*
        luaL_argcheck(L, len <= ld - pos, 2, "data string too short");
        */
        if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "test_txt string too short: expect length %d buffer length %d",len,ld -pos-1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);
    }

    if(pos < ld) {
        /*alarm id */
        size_t len = data[pos];
         if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "alarm_id string too short: expect length %d buffer length %d",len,ld -pos -1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);
    }

     if(pos < ld) {
        /*PROG_TXT */
        size_t len = data[pos];
         if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "prog__txt string too short: expect length %d buffer length %d",len,ld -pos -1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);
    }
    
     if(pos < ld) {
        /*RSLT_TXT */
        size_t len = data[pos];
         if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "rslt_txt string too short: expect length %d buffer length %d",len,ld -pos -1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);
    }
    if(pos < ld ) {
       res = (LUA_INT) (unsigned char) data[pos];
        pos++;
        n++;
        push_int(L, res);
        lua_rawseti(L,-2,n);
    }
    if(pos <ld ) {

      /*SPIN_MAP */
      if(pos + 2 > ld) {
      luaL_argerror(L, 2, "SPIN_MAP data string too short");
      }
    if(h.endian == BIG) {
      len = read_u16be((unsigned char*) data +pos);
    }
    else {
      len = read_u16le((unsigned char*) data +pos);
    }
    len = (len / 8) + (len % 8 == 0 ? 0 : 1);
    if( len > ld - pos) {
      const char *msg = lua_pushfstring(L, "SPIN_MAP data too short: expect length %d buffer length %d",len,ld -pos);
      luaL_argerror(L, 2, msg);
    }

    lua_pushlstring(L, data+pos, len);
    pos += len;
    n++;
    lua_rawseti(L,-2,n);
    }
    done:
    lua_pushinteger(L, pos + 1);  

    return 2;
}
static int b_unpack_ptr(lua_State *L) {
    Header h;
    size_t ld;
    const char *fmt = luaL_checkstring(L, 1);
    const char *data = luaL_checklstring(L, 2, &ld);
    size_t pos = (size_t)luaL_optinteger(L, 3, 1) - 1;
    float f;
    int n = 0; /*num of results */
    luaL_argcheck(L, pos <= ld, 3, "initial position out of string");
    defaultoptions(&h);
    switch(*fmt) {
        case '>': h.endian = BIG; break;
        case '<': h.endian = LITTLE; break;
        default: {
        const char *msg = lua_pushfstring(L, "invalid format option '%c'", *fmt);
        luaL_argerror(L, 1, msg);
        }
    }
    if(ld - pos < 8) {
        const char *msg = lua_pushfstring(L, "data string too short %d",ld);
        luaL_argerror(L, 2, msg);
    }
    //luaL_checkstack(L, 21, "too many results in stack");
    luaL_checkstack(L, 2, "too many results in stack");
    lua_createtable(L, 15, 0);    /* create table on stack */

    /* test_num  */
    //lua_Number res = getinteger(data+pos,h.endian,0, 4);   
    LUA_INT res;
    if(h.endian == BIG) {
        res = (LUA_INT) read_u32be((unsigned char*)data+pos);
    }
    else {
        res = (LUA_INT) read_u32le((unsigned char*)data+pos);
    }
    pos += 4;
    n++;
    push_int(L, res);
    lua_rawseti(L,-2,n);

    /* head_num */
    // res = getinteger(data+pos,h.endian,0,1);
    res = (LUA_INT) (unsigned char) data[pos];
    pos++;
    push_int(L, res);
    n++;
    lua_rawseti(L,-2,n);

    /* site_num  */
    //res = getinteger(data+pos,h.endian,0,1);
    res = (LUA_INT) (unsigned char) data[pos];
    pos++;
    push_int(L, res);
    n++;
    lua_rawseti(L,-2,n);

    /* test_flg */
    //res = getinteger(data+pos,h.endian,0,1);
    res = (LUA_INT) (unsigned char) data[pos];
    pos++;
    push_int(L, res);
    n++;
    lua_rawseti(L,-2,n);

    /* parm_flg */
    //res = getinteger(data+pos,h.endian,0,1);
    res = (LUA_INT) (unsigned char) data[pos];
    pos++;
    n++;
    push_int(L, res);
    lua_rawseti(L,-2,n);
    
    
    /* RESULT  */
    if(pos >= ld) { goto done; }
    
    // ld - pos >= 4 
    if(pos + 4 > ld) {
      luaL_argerror(L,2,"result string too short");
    }
    memcpy(&f, data+pos, 4);
    correctbytes((char *)&f, sizeof(f), h.endian);
    pos += 4;
    lua_pushnumber(L, f);
    n++;
    lua_rawseti(L,-2,n);

    /* test_txt  */
    if(pos < ld) {
        size_t len = (unsigned char)data[pos];
        /*
        luaL_argcheck(L, len <= ld - pos, 2, "data string too short");
        */
        if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "test_txt string too short: expect length %d buffer length %d",len,ld -pos-1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);

    }
    if(pos < ld) {
        /*alarm id */
        size_t len = data[pos];
         if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "alarm_id string too short: expect length %d buffer length %d",len,ld -pos-1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);

    }
    
    unsigned char opt_flag = 0;
    if(pos < ld) {
        /* opt flag */
        //res = getinteger(data+pos,h.endian,0,1);
        res = (LUA_INT) (unsigned char) data[pos];
        opt_flag = (unsigned char) data[pos];
        pos++;
        push_int(L, res);
        n++;
        lua_rawseti(L,-2,n);

    }
    else { 
        
        goto done;
    }
    /* res_scale */
    if(pos < ld) {
        /* sign I1 */
       // res = getinteger(data+pos,h.endian,1,1);
        res = (LUA_INT) ( char) data[pos]; 
        pos++;
        n++;
        if( !(opt_flag & 0x01)) {
          push_int(L, res);
          lua_rawseti(L,-2,n);
        } 
        
        
    }
    /* llm_scale */
    if(pos < ld) {
        /* sign I1 */
        //res = getinteger(data+pos,h.endian,1,1);
        res = (LUA_INT) ( char) data[pos];
        pos++;
        n++;
        if( !(opt_flag & 0x50) ) {
          push_int(L, res);
          lua_rawseti(L,-2,n);
        } 
        
    }
     /* hlm_scale */
    if(pos < ld) {
        /* sign I1 */
       // res = getinteger(data+pos,h.endian,1,1);
        res = (LUA_INT) ( char) data[pos];
        pos++;
        n++;
        if(!(opt_flag & 0xA0)) {
          push_int(L, res);
          lua_rawseti(L,-2,n);
        }
    }
    
    /* lo_limit */
    if(pos < ld) {
        /* float  */
         if(pos + 4 > ld) {
          luaL_argerror(L,2,"result string too short");
         }
        n++;
        if( !(opt_flag & 0x50) ) { 
        memcpy(&f, data+pos, 4);
        correctbytes((char *)&f, sizeof(f), h.endian);
        lua_pushnumber(L, f);
        lua_rawseti(L,-2,n);
        }  
        pos += 4;
    }
    
     /* hi_limit */
    if(pos < ld) {
        /* float  */
         if(pos + 4 > ld) {
          luaL_argerror(L,2,"result string too short");
          }
        n++;
        if(!(opt_flag & 0xA0)) {  
         memcpy(&f, data+pos, 4);
         correctbytes((char *)&f, sizeof(f), h.endian);
          lua_pushnumber(L, f);
          lua_rawseti(L,-2,n);
        } 
        pos += 4;
    }
    
    /* units */
    if(pos < ld) {
        size_t len = data[pos];
        if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "units string too short: expect length %d buffer length %d",len,ld -pos -1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);
    }
    /* c_resfmt */
    if(pos < ld) {
        size_t len = data[pos];
        if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "c_resfmt string too short: expect length %d buffer length %d",len,ld -pos -1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);
    }
    /* c_llmfmt */
    if(pos < ld) {
        size_t len = data[pos];
        if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "c_llmfmt string too short: expect length %d buffer length %d",len,ld -pos -1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);
    }
    
    /* c_hlmfmt */
    if(pos < ld) {
        size_t len = data[pos];
         if( len >= ld - pos) {
            const char *msg = lua_pushfstring(L, "c_hlmfmt string too short: expect length %d buffer length %d",len,ld -pos -1);
            luaL_argerror(L, 2, msg);
        }
        lua_pushlstring(L, data+pos+1, len);
        n++;
        pos += len + 1;
        lua_rawseti(L,-2,n);
    }
    
    /* lo_spec */
     if(pos < ld) {
        /* float  */
         if(pos + 4 > ld) {
          luaL_argerror(L,2,"result string too short");
        }        
        n++;
        if(!(opt_flag & 0x04)) {
         memcpy(&f, data+pos, 4);
         correctbytes((char *)&f, sizeof(f), h.endian);
         
          lua_pushnumber(L, f);
          lua_rawseti(L,-2,n);
        } 
        pos += 4;
    }
    
    /* hi_spec */
     if(pos < ld) {
        /* float  */
         if(pos + 4 > ld) {
          luaL_argerror(L,2,"result string too short");
        }
        n++;
        if(!(opt_flag & 0x08)) {
         memcpy(&f, data+pos, 4);
         correctbytes((char *)&f, sizeof(f), h.endian);
        
         
          lua_pushnumber(L, f);
          lua_rawseti(L,-2,n);
        } 
        pos += 4;
    }
    done:
    
    lua_pushinteger(L, pos + 1);  
    return 2;
}


// C function: returns last element of an array (or nil on error)
static int get_last_from_stack_table(lua_State *L) {
    // 1. Verify stack index 1 really holds a table
    if (!lua_istable(L, -1)) {
        //lua_pushnil(L);    // not a table → return nil
        luaL_error(L,"expect table");
        return 1;
    }

    // 2. Get length of table at index 1
    lua_Integer len = luaL_len(L, -1);
    if (len == 0) {
       // lua_pushnil(L);    // empty table → return nil
        luaL_error(L,"empty array");
        return 1;
    }

    // 3. Push element at key = len
    lua_rawgeti(L, -1, len);   // pushes value at table[len], nil if absent
    // 4. That’s it — return what’s now on stack top
    return 1;
}

static int b_unpack_to_larray (lua_State *L) {
  Header h;
  const char *fmt = luaL_checkstring(L, 1);
  size_t ld;
  const char *data = luaL_checklstring(L, 2, &ld);
  size_t pos = (size_t)luaL_optinteger(L, 3, 1) - 1;
  int n = 0;  /* number of elements */
  luaL_argcheck(L, pos <= ld, 3, "initial position out of string");
  defaultoptions(&h);
   /* stack space for item + next position */
   /* this sub only return 2 items, 1st array, 2nd bytes read so far */
  luaL_checkstack(L, 2, "too many results");
  lua_createtable(L, 5, 0);    /* create table on stack */
  
  while (*fmt) {
    int opt = *fmt++;
    size_t size = optsize(L, opt, &fmt);
    pos += gettoalign(pos, &h, opt, size);
    /*
    luaL_argcheck(L, size <= ld - pos, 2, "data string too short");
    this function accepts shorter data than format 
    */
    if( pos >= ld) {
        if(opt == 'c' && size == 0 ) {
          // handle Bc0 cases 

        }else { 
        break;
        }
    }
   
    switch (opt) {
      case 'b': case 'B': case 'h': case 'H':
      case 'l': case 'L': case 'T': case 'i':  case 'I': {  /* integer types */
        int issigned = islower(opt);
        LUA_INT res = getinteger(data+pos, h.endian, issigned, size);
        push_int(L, res); n++;
        lua_rawseti(L,-2,n);
        break;
      }
      case 'x': {
        break;
      }
      case 'f': {
        float f;
        memcpy(&f, data+pos, size);
        correctbytes((char *)&f, sizeof(f), h.endian);
        lua_pushnumber(L, f); n++;
        lua_rawseti(L,-2,n);
        break;
      }
      case 'd': {
        double d;
        memcpy(&d, data+pos, size);
        correctbytes((char *)&d, sizeof(d), h.endian);
        lua_pushnumber(L, d); n++;
        lua_rawseti(L,-2,n);
        break;
      }
      case 'c': {
        if (size == 0) {

          get_last_from_stack_table(L);  /* get last element from table */
          if (n == 0 || !lua_isnumber(L, -1))
            luaL_error(L, "format 'c0' needs a previous size");
          size = lua_tonumber(L, -1);
           lua_pop(L, 1); n--;
           if( size > ld - pos) {
            const char *msg = lua_pushfstring(L, "string too short: expect length %d buffer length %d",size,ld -pos );
            luaL_argerror(L, 2, msg);
        }
          //printf("c size in %ld pos is %ld data len %ld\n",size,pos,ld);
          // pos < ld 
          // pos + size < ld 
          //luaL_argcheck(L, size < ld - pos, 2, "data string too short");
        }
        lua_pushlstring(L, data+pos, size); n++;
        lua_rawseti(L,-2,n);
        break;
      }
      case 's': {
        const char *e = (const char *)memchr(data+pos, '\0', ld - pos);
        if (e == NULL)
          luaL_error(L, "unfinished string in data");
        size = (e - (data+pos)) + 1;
        lua_pushlstring(L, data+pos, size - 1); n++;
        lua_rawseti(L,-2,n);
        break;
      }
     
      default: controloptions(L, opt, &fmt, &h);
    }
    pos += size;
  }
  lua_pushinteger(L, pos + 1);  /* next position */
  return 2;
}

static int b_unpack (lua_State *L) {
  Header h;
  const char *fmt = luaL_checkstring(L, 1);
  size_t ld;
  const char *data = luaL_checklstring(L, 2, &ld);
  size_t pos = (size_t)luaL_optinteger(L, 3, 1) - 1;
  int n = 0;  /* number of results */
  luaL_argcheck(L, pos <= ld, 3, "initial position out of string");
  defaultoptions(&h);
  while (*fmt) {
    int opt = *fmt++;
    size_t size = optsize(L, opt, &fmt);
    pos += gettoalign(pos, &h, opt, size);
    luaL_argcheck(L, size <= ld - pos, 2, "data string too short");
    
    /* stack space for item + next position */
    luaL_checkstack(L, 2, "too many results");
    switch (opt) {
      case 'b': case 'B': case 'h': case 'H':
      case 'l': case 'L': case 'T': case 'i':  case 'I': {  /* integer types */
        int issigned = islower(opt);
        LUA_INT res = getinteger(data+pos, h.endian, issigned, size);
        push_int(L, res); n++;
        break;
      }
      case 'x': {
        break;
      }
      case 'f': {
        float f;
        memcpy(&f, data+pos, size);
        correctbytes((char *)&f, sizeof(f), h.endian);
        lua_pushnumber(L, f); n++;
        break;
      }
      case 'd': {
        double d;
        memcpy(&d, data+pos, size);
        correctbytes((char *)&d, sizeof(d), h.endian);
        lua_pushnumber(L, d); n++;
        break;
      }
      case 'c': {
        if (size == 0) {
          if (n == 0 || !lua_isnumber(L, -1))
            luaL_error(L, "format 'c0' needs a previous size");
          size = lua_tonumber(L, -1);
          lua_pop(L, 1); n--;
          luaL_argcheck(L, size <= ld - pos, 2, "data string too short");
        }
        lua_pushlstring(L, data+pos, size); n++;
        break;
      }
      case 's': {
        const char *e = (const char *)memchr(data+pos, '\0', ld - pos);
        if (e == NULL)
          luaL_error(L, "unfinished string in data");
        size = (e - (data+pos)) + 1;
        lua_pushlstring(L, data+pos, size - 1); n++;
        break;
      }
      
      default: controloptions(L, opt, &fmt, &h);
    }
    pos += size;
  }
  lua_pushinteger(L, pos + 1);  /* next position */
  return n + 1;
}


static int b_size (lua_State *L) {
  Header h;
  const char *fmt = luaL_checkstring(L, 1);
  size_t pos = 0;
  defaultoptions(&h);
  while (*fmt) {
    int opt = *fmt++;
    size_t size = optsize(L, opt, &fmt);
    pos += gettoalign(pos, &h, opt, size);
    if (opt == 's')
      luaL_argerror(L, 1, "option 's' has no fixed size");
    else if (opt == 'c' && size == 0)
      luaL_argerror(L, 1, "option 'c0' has no fixed size");
    if (!isalnum(opt))
      controloptions(L, opt, &fmt, &h);
    pos += size;
  }
  lua_pushinteger(L, pos);
  return 1;
}

/* }====================================================== */



static const struct luaL_Reg thislib[] = {
  {"pack", b_pack},
  {"unpack", b_unpack},
  {"size", b_size},
  {"stdf_read_ptr",b_unpack_ptr},
  {"unpack_to_array",b_unpack_to_larray},   
  {"stdf_read_mpr",b_unpack_mpr},
  {"stdf_read_ftr",b_unpack_ftr},
  {NULL, NULL}
};


LUALIB_API int luaopen_struct (lua_State *L);

LUALIB_API int luaopen_struct (lua_State *L) {
  luaL_register(L, "struct", thislib);
  return 1;
}


/******************************************************************************
* Copyright (C) 2010-2018 Lua.org, PUC-Rio.  All rights reserved.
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

