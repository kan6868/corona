import sys,struct,os,subprocess,tempfile
out,luac,*src=sys.argv[1:]
U=lambda v:struct.pack('<I',v); al=lambda n:(n+3)&~3
E=[]
for s in src:
    t=tempfile.mktemp(); subprocess.check_call([luac]+(['-s'] if os.environ.get('STRIP') else [])+['-o',t,s]); d=open(t,'rb').read(); os.remove(t)
    E.append((os.path.basename(s)[:-4].encode()+b'.lu',d))
clen=4+sum(12+al(len(n)+1) for n,_ in E)
off=4+clen+8
c=U(len(E)); o=off; body=b''
for n,d in E:
    c+=U(1)+U(o)+U(len(n))+n.ljust(al(len(n)+1),b'\0')
    b=U(2)+U(4+al(len(d)))+U(len(d))+d.ljust(al(len(d)),b'\0'); body+=b; o+=len(b)
open(out,'wb').write(b'rac'+bytes([int(os.environ.get('CARV','1'))])+U(1)+U(clen)+c+body+U(0xFFFFFFFF)+U(0))
