"""Owned classic RTMP/TLS source exercised through the compiled native downloader."""
import argparse
import contextlib
import datetime
import hashlib
import ipaddress
import json
import os
from pathlib import Path
import select
import socket
import socketserver
import sqlite3
import ssl
import struct
import subprocess
import sys
import tempfile
import threading
import time
from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import rsa
from cryptography.x509.oid import NameOID
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'support'))
from proxy_fixture import RecordingProxy
from completion_scan_test import scan_arguments
from native_budget_test import seed, usage, policy

def exact(s,n):
    b=bytearray()
    while len(b)<n:
        part=s.recv(n-len(b))
        if not part: raise EOFError()
        b.extend(part)
    return bytes(b)

def amf(v):
    if v is None: return b'\x05'
    if isinstance(v,bool): return b'\x01'+bytes([v])
    if isinstance(v,(float,int)): return b'\0'+struct.pack('>d',v)
    if isinstance(v,str):
        b=v.encode();return b'\x02'+len(b).to_bytes(2,'big')+b
    if isinstance(v,dict):
        return b'\x03'+b''.join(len(k.encode()).to_bytes(2,'big')+k.encode()+amf(x) for k,x in v.items())+b'\0\0\x09'
    raise ValueError(v)

def arguments(body):
    at=0
    def value():
        nonlocal at
        kind=body[at];at+=1
        if kind in (5,6):return None
        if kind==0:
            v=struct.unpack_from('>d',body,at)[0];at+=8;return v
        if kind==1:v=bool(body[at]);at+=1;return v
        if kind==2:
            n=int.from_bytes(body[at:at+2],'big');at+=2;v=body[at:at+n].decode();at+=n;return v
        if kind==3:
            result={}
            while body[at:at+3]!=b'\0\0\x09':
                n=int.from_bytes(body[at:at+2],'big');at+=2;k=body[at:at+n].decode();at+=n;result[k]=value()
            at+=3;return result
        raise ValueError(kind)
    result=[]
    while at<len(body):result.append(value())
    return result

def wire(kind,body,stream=0,timestamp=0,chunk=128,channel=3):
    header=bytes([channel])+min(timestamp,0xffffff).to_bytes(3,'big')+len(body).to_bytes(3,'big')+bytes([kind])+struct.pack('<I',stream)
    extension=struct.pack('>I',timestamp) if timestamp>=0xffffff else b''
    return header+extension+(bytes([0xc0|channel])+extension).join(body[i:i+chunk] for i in range(0,len(body),chunk))

def receive(s):
    h=exact(s,12);assert h[0]>>6==0
    n=int.from_bytes(h[4:7],'big');b=bytearray()
    while len(b)<n:
        if b: assert exact(s,1)==bytes([0xc0|(h[0]&63)])
        b.extend(exact(s,min(128,n-len(b))))
    return h[7],int.from_bytes(h[8:12],'little'),bytes(b)

def generate(muxer,root):
    source=Path(__file__).resolve().parents[1]/'fixtures/media/dash-live.h264'
    out=root/'source.flv'
    tool(muxer,['-hide_banner','-v','error','-nostdin','-n','-fflags','+genpts','-r','10','-i',source,
                '-f','lavfi','-i','sine=frequency=440:sample_rate=48000','-t','4','-c:v','copy','-c:a','aac','-b:a','64k','-f','flv',out])
    data=out.read_bytes();at=int.from_bytes(data[5:9],'big')+4;tags=[]
    while at<len(data):
        n=int.from_bytes(data[at+1:at+4],'big');t=int.from_bytes(data[at+4:at+7],'big')+(data[at+7]<<24)
        assert at+15+n<=len(data) and int.from_bytes(data[at+11+n:at+15+n],'big')==n+11
        tags.append((data[at],data[at+11:at+11+n],t));at+=15+n
    assert {x[0] for x in tags}>={8,9,18}
    return tags

def tool(program,args):
    r=subprocess.run([str(program),*map(str,args)],capture_output=True,timeout=45)
    assert r.returncode==0,(program,r.stdout[-1000:],r.stderr[-1500:]);return r.stdout

def state(data):
    with contextlib.closing(sqlite3.connect(data/'tasks.db')) as db:
        db.row_factory=sqlite3.Row;return dict(db.execute('SELECT * FROM tasks').fetchone())

class Source(socketserver.ThreadingTCPServer):
    allow_reuse_address=True;daemon_threads=True
    def __init__(self,tags,tls=None):
        self.tags,self.tls=tags,tls;self.commands=[];self.errors=[];self.acks=0;self.pongs=0;self.connections=0
        self.counter=None;self.started=threading.Event();self.hold=threading.Event();self.hold.set()
        super().__init__(('127.0.0.1',0),Handler);self.thread=threading.Thread(target=self.serve_forever,daemon=True);self.thread.start()
    def get_request(self):
        c,a=super().get_request();self.connections+=1
        if self.tls:
            try:c=self.tls.wrap_socket(c,server_side=True)
            except Exception:c.close();raise
        return c,a
    def url(self,mode='normal',host='127.0.0.1'):
        return f'{"rtmps" if self.tls else "rtmp"}://{host}:{self.server_address[1]}/app/{mode}?token=owned-token'
    def close(self):self.hold.set();self.shutdown();self.server_close();self.thread.join(timeout=5)

class Handler(socketserver.BaseRequestHandler):
    def handle(self):
        s=self.request;s.settimeout(10);server=self.server
        try:
            c=exact(s,1537);assert c[0]==3
            s1=bytes(1536);s.sendall(b'\3'+s1+c[1:]);assert exact(s,1536)==s1
            kind,stream,body=receive(s);connect=arguments(body);assert kind==20 and connect[:2]==['connect',1.0]
            assert connect[2]['app']=='app' and connect[2]['objectEncoding']==0
            server.commands.append(connect)
            s.sendall(wire(20,b''.join(amf(v) for v in ['_result',1,None,{'code':'NetConnection.Connect.Success'}])))
            kind,stream,body=receive(s);assert arguments(body)==['createStream',2.0,None]
            s.sendall(wire(20,b''.join(amf(v) for v in ['_result',2,None,1])))
            kind,stream,body=receive(s);play=arguments(body);assert play[:3]==['play',0.0,None] and stream==1
            server.commands.append(play)
            if server.counter:
                server.counter.write_text(str(sum(1 for row in server.commands if row[0]=='play')))
            mode=play[3].split('?')[0];assert '?token=owned-token' in play[3]
            if mode=='refused':
                s.sendall(wire(20,b''.join(amf(v) for v in ['onStatus',0,None,{'level':'error','code':'NetStream.Play.StreamNotFound'}]),1));return
            s.sendall(wire(20,b''.join(amf(v) for v in ['onStatus',0,None,{'level':'status','code':'NetStream.Play.Start'}]),1))
            def control():
                k,_,b=receive(s)
                if k==3:server.acks+=1
                if k==4 and b[:2]==b'\0\7':server.pongs+=1
            def drain():
                # One thread owns each SSL socket; never concurrently read and
                # write its TLS state. Plain TCP follows the identical lifecycle.
                while (isinstance(s,ssl.SSLSocket) and s.pending()) or select.select([s],[],[],0)[0]:
                    control()
            s.sendall(wire(5,struct.pack('>I',512),channel=2))
            s.sendall(wire(4,b'\0\6'+struct.pack('>I',123),channel=2))
            if mode=='bad-chunk':s.sendall(wire(1,struct.pack('>I',0),channel=2));return
            chunk=1024;s.sendall(wire(1,struct.pack('>I',chunk),channel=2))
            selected=server.tags
            if mode=='audio-only':selected=[row for row in selected if row[0]==8]
            if mode=='metadata-only':selected=[row for row in selected if row[0]==18]
            if mode=='configuration-only':selected=[row for row in selected if row[0]==18 or row[0] in (8,9) and row[1][1]==0]
            if mode=='large':selected=[(k,b,t+repeat*5000) for repeat in range(40) for k,b,t in server.tags if repeat==0 or k!=18]
            for i,(kind,body,timestamp) in enumerate(selected):
                if mode=='bad-codec' and kind==9:body=bytes([0x1f])+body[1:]
                if mode=='truncated' and kind==9 and len(body)>100:
                    s.sendall(wire(kind,body,1,timestamp,chunk)[:-7]);return
                if mode=='extended':timestamp+=0x1000000
                packet=wire(kind,body,1,timestamp,chunk,6 if kind==9 else 5)
                # Independent partial network writes exercise exact IO without redefining message units.
                for pos in range(0,len(packet),71):s.sendall(packet[pos:pos+71])
                drain()
                if i>8:server.started.set()
                if mode=='held' and i>12:server.hold.wait(10)
                if mode=='slow':time.sleep(.025)
            s.sendall(wire(20,b''.join(amf(v) for v in ['onStatus',0,None,{'level':'status','code':'NetStream.Play.Stop'}]),1,chunk=chunk))
            # Keep the receive direction alive until the client has consumed
            # Stop and closed. A timer-based close can reset buffered media
            # while a throttled reader is still acknowledging it (notably TCP
            # on Linux). Retain the existing bounded socket IO budget.
            while True:control()
        except (OSError,EOFError):pass
        except Exception as e:server.errors.append(repr(e))

def certificate(root):
    key=rsa.generate_private_key(public_exponent=65537,key_size=2048)
    name=x509.Name([x509.NameAttribute(NameOID.COMMON_NAME,'owned-stream')]);now=datetime.datetime.now(datetime.timezone.utc)
    cert=(x509.CertificateBuilder().subject_name(name).issuer_name(name).public_key(key.public_key()).serial_number(x509.random_serial_number())
          .not_valid_before(now-datetime.timedelta(minutes=1)).not_valid_after(now+datetime.timedelta(hours=1))
          .add_extension(x509.BasicConstraints(ca=True,path_length=0),True)
          .add_extension(x509.SubjectAlternativeName([x509.IPAddress(ipaddress.ip_address('127.0.0.1'))]),False).sign(key,hashes.SHA256()))
    ca,k=root/'ca.pem',root/'key.pem';ca.write_bytes(cert.public_bytes(serialization.Encoding.PEM));k.write_bytes(key.private_bytes(serialization.Encoding.PEM,serialization.PrivateFormat.PKCS8,serialization.NoEncryption()))
    tls=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER);tls.load_cert_chain(ca,k);return ca,tls

def exercise(cli,muxer,scanner):
    probe=muxer.with_name('ffprobe.exe' if os.name=='nt' else 'ffprobe')
    with tempfile.TemporaryDirectory(prefix='maskpilot-rtmp-') as tmp:
        root=Path(tmp).resolve();tags=generate(muxer,root);source=Source(tags);ca,tls=certificate(root);secure=Source(tags,tls)
        try:
            def call(label,mode='normal',success=True,options=(),prefix=(),env=None,url=None,resume=None,decode=True,expected_tracks=frozenset(('audio','video'))):
                case=root/label;out,data=case/'record.flv',case/'data'
                command=[cli,*prefix]
                command+=['--resume',resume,data] if resume else [url or source.url(mode),out,data,'--live-rtmp']
                r=subprocess.run(list(map(str,[*command,*options])),capture_output=True,timeout=50,env=env)
                assert (r.returncode==0)==success,(label,r.returncode,r.stdout[-1800:],r.stderr[-1800:],source.errors,secure.errors)
                if success and decode:
                    tool(muxer,['-v','error','-err_detect','explode','-i',out,'-f','null','-'])
                    streams=json.loads(tool(probe,['-v','error','-show_entries','stream=codec_type,duration','-of','json',out]))['streams']
                    assert {x['codec_type'] for x in streams}==expected_tracks,(label,streams)
                    assert state(data)['state']==9 and state(data)['live_format']==1
                elif not success:assert not out.exists(),label
                return out,data,r
            call('plain');call('extended',mode='extended');call('audio-only',mode='audio-only',expected_tracks={'audio'});call('size-boundary',mode='large',options=['--live-max-bytes','1048576']);assert source.acks>0 and source.pongs>0
            # The source must retain its control direction while a real slow
            # consumer drains buffered audio and sends acknowledgments.
            data=root/'audio-drain/data';seed(cli,data,0)
            with contextlib.closing(sqlite3.connect(data/'tasks.db')) as db:
                db.execute('UPDATE download_queues SET download_limit=16384');db.commit()
            call('audio-drain',mode='audio-only',expected_tracks={'audio'})
            print('PASS real native RTMP AVC/AAC FLV decode, partial IO, extended timestamp, ack and ping',flush=True)
            env=os.environ.copy();env['MASKPILOT_STREAM_CA_BUNDLE']=str(ca)
            call('tls',url=secure.url(),env=env)
            before=len(secure.commands);call('untrusted-tls',url=secure.url(),success=False)
            assert len(secure.commands)==before
            for bad in ['relative.pem',str(root)]:
                badenv=env.copy();badenv['MASKPILOT_STREAM_CA_BUNDLE']=bad
                connections=secure.connections;call('bad-ca-'+str(len(bad)),url=secure.url(),env=badenv,success=False)
                assert secure.connections==connections
            print('PASS real RTMPS TLS with explicit private CA; untrusted certificate and invalid CA send no commands',flush=True)
            for kind in ['http','socks5']:
                proxy=RecordingProxy(kind,'owned-user','owned-password',mappings={'rtmp.invalid':'127.0.0.1'})
                try:
                    call('proxy-'+kind,url=source.url(host='rtmp.invalid'),options=['--proxy',proxy.url(),'--proxy-user','owned-user','--proxy-password','owned-password'])
                    call('tls-proxy-'+kind,url=secure.url(),env=env,options=['--proxy',proxy.url(),'--proxy-user','owned-user','--proxy-password','owned-password'])
                    before_tls=len(secure.commands)
                    call('tls-hostname-'+kind,url=secure.url(host='rtmp.invalid'),env=env,success=False,options=['--proxy',proxy.url(),'--proxy-user','owned-user','--proxy-password','owned-password'])
                    assert len(secure.commands)==before_tls
                    assert proxy.state['auth_accepted'] and any('rtmp.invalid' in str(x) for x in proxy.state['destinations'])
                    before=len(source.commands)
                    call('wrong-proxy-'+kind,success=False,options=['--proxy',proxy.url(),'--proxy-user','owned-user','--proxy-password','wrong'])
                    assert len(source.commands)==before
                finally:proxy.close()
            print('PASS selected authenticated HTTP tunnel/SOCKS remote DNS and no direct fallback',flush=True)
            for mode in ['refused','bad-chunk','bad-codec','truncated','metadata-only','configuration-only']:call(mode,mode,False)
            for i,url in enumerate(['rtmp://127.0.0.1/no-stream','rtmp://127.0.0.1/app/live#fragment','rtmp://127.0.0.1/app/%0alive']):call('url-'+str(i),url=url,success=False)
            call('http-authority',success=False,options=['--cookie','private'])
            call('wrong-mode',success=False,url='http://127.0.0.1:1/source.flv')
            scan_out=root/'scan/record.flv';record=root/'scan/result.json'
            call('scan',success=False,prefix=scan_arguments(scanner,'reject',record,scan_out));assert record.exists()
            data=root/'budget/data';seed(cli,data,16384);call('budget',success=False)
            assert usage(data)==(16384,16384) and state(data)['state']==17
            policy(data,1048576);call('budget',resume=state(data)['id'])
            print('PASS malformed/source/credential/scan refusals and exact quota stop with fresh resume',flush=True)
            # Durable paused configuration requires no source contact until explicit resume.
            data=root/'rate/data';seed(cli,data,0)
            with contextlib.closing(sqlite3.connect(data/'tasks.db')) as db:
                db.execute('UPDATE download_queues SET download_limit=16384');db.commit()
            started=time.monotonic();call('rate',mode='large',options=['--live-duration','2'])
            assert 1.7<=time.monotonic()-started<10
            before=len(source.commands);_,data,r=call('paused',options=['--paused'],decode=False)
            assert not (root/'paused/record.flv').exists() and len(source.commands)==before and state(data)['live_format']==1
            call('paused',resume=state(data)['id'])
            # A forced exit cannot publish or append stale stream data on the next run.
            source.started.clear();source.hold.clear();out,data=root/'crash/record.flv',root/'crash/data'
            p=subprocess.Popen(list(map(str,[cli,source.url('held'),out,data,'--live-rtmp'])),stdout=subprocess.PIPE,stderr=subprocess.PIPE)
            try:
                assert source.started.wait(15);p.kill();p.communicate(timeout=10)
            finally:
                source.hold.set()
                if p.poll() is None:p.kill();p.communicate(timeout=10)
            assert not out.exists();call('crash',resume=state(data)['id'])
            assert not source.errors and not secure.errors,(source.errors,secure.errors)
            print('PASS paused task/reopen and forced-exit fresh recording without stale publication',flush=True)
        finally:source.close();secure.close()

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--cli',type=Path);p.add_argument('--muxer',required=True,type=Path);p.add_argument('--scanner',type=Path);p.add_argument('--serve',action='store_true');p.add_argument('--counter',type=Path);o=p.parse_args()
    if o.serve:
        with tempfile.TemporaryDirectory(prefix='maskpilot-rtmp-native-') as tmp:
            source=Source(generate(o.muxer.resolve(),Path(tmp).resolve()));source.counter=o.counter
            try:
                print(json.dumps({'url':source.url('slow')}),flush=True);sys.stdin.buffer.read()
            finally:source.close()
    else:
        assert o.cli and o.scanner
        exercise(o.cli.resolve(),o.muxer.resolve(),o.scanner.resolve())
