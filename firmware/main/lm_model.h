#pragma once
#define LM_COMPRESSED_BYTES 1355878u
#define LM_RAW_BYTES 3145648u
#define LM_PACKED_BYTES 1674800u
#define LM_COMPRESSED_CRC 0x45d6b187u

// (raw_offset, element_count, packed_offset), generated from W8 shape.
static constexpr unsigned LM_PACKED_SEGMENTS[][3]={
  {46528u,262144u,46528u},
  {412096u,196608u,281024u},
  {611776u,65536u,382400u},
  {679360u,196608u,417216u},
  {879040u,196608u,518592u},
  {1077696u,196608u,618944u},
  {1277376u,65536u,720320u},
  {1344960u,196608u,755136u},
  {1544640u,196608u,856512u},
  {1743296u,196608u,956864u},
  {1942976u,65536u,1058240u},
  {2010560u,196608u,1093056u},
  {2210240u,196608u,1194432u},
  {2408896u,196608u,1294784u},
  {2608576u,65536u,1396160u},
  {2676160u,196608u,1430976u},
  {2875840u,196608u,1532352u},
  {3074496u,768u,1632704u},
  {3075328u,6144u,1633152u},
  {3083808u,4096u,1638560u},
  {3087968u,4096u,1640672u},
  {3095136u,14336u,1645792u},
  {3109696u,14336u,1653184u},
  {3127104u,4096u,1663424u},
  {3131264u,4096u,1665536u},
  {3138432u,3072u,1670656u},
  {3141552u,3072u,1672240u},
};
static inline bool lm_unpack_inplace(uint8_t *buf,size_t raw_bytes,size_t packed_bytes) {
  if(!buf||raw_bytes!=LM_RAW_BYTES||packed_bytes!=LM_PACKED_BYTES)return false;
  size_t end=raw_bytes,pend=packed_bytes;
  for(size_t i=sizeof(LM_PACKED_SEGMENTS)/sizeof(LM_PACKED_SEGMENTS[0]);i-->0;){
    size_t off=LM_PACKED_SEGMENTS[i][0],n=LM_PACKED_SEGMENTS[i][1],poff=LM_PACKED_SEGMENTS[i][2];
    if(off+n>end||poff+n/2>pend||end-off-n!=pend-poff-n/2)return false;
    memmove(buf+off+n,buf+poff+n/2,end-off-n);
    for(size_t j=n;j-->0;){unsigned v=(buf[poff+(j>>1)]>>((j&1)*4))&15;buf[off+j]=(uint8_t)(int(v)-8);}
    end=off;pend=poff;
  }
  return end==pend;
}
