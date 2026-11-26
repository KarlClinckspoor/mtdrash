import sys
T="END FOR NEXT DATA INPUT# INPUT DIM READ LET GOTO RUN IF RESTORE GOSUB RETURN REM STOP ON WAIT LOAD SAVE VERIFY DEF POKE PRINT# PRINT CONT LIST CLR CMD SYS OPEN CLOSE GET NEW TAB( TO FN SPC( THEN NOT STEP + - * / ^ AND OR > = < SGN INT ABS USR FRE POS SQR RND LOG EXP COS SIN TAN ATN PEEK LEN STR$ VAL ASC CHR$ LEFT$ RIGHT$ MID$ GO".split()
def ch(c):
    if 0x20<=c<0x5b or c in(0x5d,): return chr(c)
    return "{%02x}"%c
d=open(sys.argv[1],'rb').read(); base=d[0]|d[1]<<8; m=d[2:]; p=0
while True:
    nxt=m[p]|m[p+1]<<8
    if nxt==0: break
    ln=m[p+2]|m[p+3]<<8; q=p+4; s=[]; inq=False; rem=False
    while m[q]:
        c=m[q]
        if c==0x22: inq=not inq; s.append('"')
        elif c>=0x80 and not inq and not rem and c-0x80<len(T):
            t=T[c-0x80]; s.append(t); rem = rem or t in("REM","DATA")
        else: s.append(ch(c))
        q+=1
    print(ln,''.join(s))
    p=nxt-base
print("; end at $%04X, file ends $%04X"%(base+p+2, base+len(m)-1), file=sys.stderr)
