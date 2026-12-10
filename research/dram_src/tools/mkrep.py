import zstandard as zs, os, sys
from concurrent.futures import ProcessPoolExecutor
FR=256*1024
def comp(chunk):
    c=zs.ZstdCompressor(level=19, write_content_size=True, write_checksum=False)
    return c.compress(chunk)
def main():
    files=open(r'P:\Code\GH_DirectStorage\research\dram_src\data\lat_list.txt').read().split()
    out=[]
    with ProcessPoolExecutor(32) as ex:
        for p in files:
            raw=zs.ZstdDecompressor().stream_reader(open(p,'rb'), read_across_frames=True).read()
            chunks=[raw[i:i+FR] for i in range(0,len(raw),FR)]
            data=b''.join(ex.map(comp,chunks))
            o=os.path.join(r'P:\Code\zg_dram\data_rep', os.path.basename(p))
            open(o,'wb').write(data); out.append(o)
            print(os.path.basename(p), len(raw), len(data), len(chunks))
    open(r'P:\Code\GH_DirectStorage\research\dram_src\data\rep_list.txt','w').write('\n'.join(out)+'\n')
if __name__=='__main__': main()

