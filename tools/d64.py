import sys,os
d=open(sys.argv[1],'rb').read(); out=sys.argv[2]
def off(t,s):
    spt=[0]+[21]*17+[19]*7+[18]*6+[17]*5
    return (sum(spt[1:t])+s)*256
t,s=18,1
while t:
    b=d[off(t,s):off(t,s)+256]
    for i in range(8):
        e=b[i*32:i*32+32]; ft=e[2]
        if ft==0: continue
        name=e[5:21].rstrip(b'\xa0').decode('latin1'); ft_,fs=e[3],e[4]; blocks=e[30]|e[31]<<8
        data=b''; tt,ss=ft_,fs
        while tt:
            sec=d[off(tt,ss):off(tt,ss)+256]
            if sec[0]==0: data+=sec[2:sec[1]+1]
            else: data+=sec[2:]
            tt,ss=sec[0],sec[1]
        la=data[0]|data[1]<<8
        print(f"{name!r:20} type={ft:02x} blocks={blocks} size={len(data)-2} load=${la:04X}-${la+len(data)-3:04X}")
        open(os.path.join(out,name.replace(' ','_')+'.prg'),'wb').write(data)
    t,s=b[0],b[1]
print("disk name:", d[off(18,0)+0x90:off(18,0)+0xa0].rstrip(b'\xa0').decode('latin1'))
