# spec.py "game:ver:acc:secs ..." -> lines; ver old|new ; each twice+ as given
import sys
R='/mnt/SDCARD/n64test'; G={'dm':(R+'/Dr Mario 64.z64',''),'fz':(R+'/F-Zero X.z64',R+'/fz.state'),'oot':('/mnt/SDCARD/Roms/Nintendo 64/Legend of Zelda, The - Ocarina of Time.z64','')}
C={'old':'/mnt/SDCARD/plorpOS/cores/arq_n64_libretro.so','new':R+'/new/arq_n64_libretro.so','mk':R+'/mk/arq_n64_libretro.so'}
C.update({v:R+f'/{v}/arq_n64_libretro.so' for v in ('vA','vB','vC','vD','u1','u2','s0','s1','s2','s3','b1','b2','b3','b4','b5','b6','b7','b8')})
n={}
for a in sys.argv[1:]:
    g,v,q,s=a.split(':'); k=f'{g}-{v}-{q}'; n[k]=n.get(k,0)+1
    print(f'{k}-{n[k]}|{s}|{C[v]}|{G[g][0]}|{R}/saves|arq_n64_gl_coverage=disabled,arq_n64_gl_shaders={q}|{G[g][1]}')
