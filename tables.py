#!/usr/bin/env python3
# Writes tables.h for vinyl.c
import math
R=48000
def norm(b0,b1,b2,a0,a1,a2): return [x/a0 for x in (b0,b1,b2,a1,a2)]
def low(f):
    w=2*math.pi*min(f,R*.45)/R;c=math.cos(w);a=math.sin(w)/1.414
    return norm((1-c)/2,1-c,(1-c)/2,1+a,-2*c,1-a)
def peak(f,q,g):
    w=2*math.pi*f/R;c=math.cos(w);a=math.sin(w)/(2*q);A=10**(g/40)
    return norm(1+a*A,-2*c,1-a*A,1+a/A,-2*c,1-a/A)
half=lambda x:max(-2**31,min(2**31-1,round(x*2**30)))     # coefficient / 2, 31 fraction bits
def arr(t,n,v): return 'static const %s %s[]%s = {%s};\n'%(t,n,' __attribute__((section(".exp")))'*(n=='EXP2'),','.join(map(str,v)))
o='/* Made by tables.py */\n'
o+=arr('int32_t','LOG2',[round(math.log2(1+i/64)*65536) for i in range(65)])
o+=arr('int32_t','EXP2',[min(2**31-1,round(2**(i/64)*2**30)) for i in range(65)])
o+=arr('int32_t','CLIP',[round(min(1,(x*(27+x*x)/(27+9*x*x)) if x<3 else 1)*2**29) for x in (i/32 for i in range(98))])
rows=[]
for i in range(9):
    t=i/8;k=1-math.exp(-2*math.pi*0.7*(35+45*t)/R)
    rows.append([round(k*2**31)]+[half(x) for x in peak(2000,.7,9*t)]+[half(x) for x in low(17000*.24**t)])
o+='static const int32_t TONE[9][11] = {%s};\n'%',\n'.join('{%s}'%','.join(map(str,r)) for r in rows)
open('tables.h','w').write(o)
