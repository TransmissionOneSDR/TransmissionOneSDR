import sys,zlib,hashlib
p=sys.argv[1]; n=int(sys.argv[2])
res=set()
for i in range(n):
    d=open(p,'rb').read()
    crc=zlib.crc32(d[512:-4])&0xffffffff
    stored=int.from_bytes(d[-4:],'little')
    res.add((hashlib.sha256(d).hexdigest(),crc==stored,len(d)))
print(n,"reads,",len(res),"distinct:",res)
