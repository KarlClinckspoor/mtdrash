import sys
from py65.devices.mpu6502 import MPU
d=open(sys.argv[1],'rb').read(); la=d[0]|d[1]<<8
mpu=MPU(); m=mpu.memory
for i,b in enumerate(d[2:]): m[la+i]=b
mpu.pc=0x120D; mpu.sp=0xFF; n=0; calls=[]
while n<50_000_000:
    if mpu.pc>=0x8000:
        sp=mpu.sp; ret=(m[0x100+((sp+1)&0xff)]|m[0x100+((sp+2)&0xff)]<<8)
        if m[(ret-2)&0xffff]==0x20 and (m[ret-1]|m[ret]<<8)==mpu.pc:
            calls.append((mpu.pc,mpu.a)); mpu.sp=(sp+2)&0xff; mpu.pc=(ret+1)&0xffff; continue
        break
    mpu.step(); n+=1
print(f"stopped at PC=${mpu.pc:04X} after {n} steps; kernal calls: {[('%04X'%p,'%02X'%a) for p,a in calls][:20]}")
print("BASIC ptrs $2B-$34:", ' '.join('%02X'%m[a] for a in range(0x2B,0x35)))
open(sys.argv[2],'wb').write(bytes(m[0:0x10000]))
