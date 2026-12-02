"""Native RTSP/TLS recordings against independent owned SDP/RTP/auth sources."""
import argparse
import base64
import contextlib
import hashlib
import json
import os
from pathlib import Path
import re
import select
import socket
import socketserver
import struct
import subprocess
import sys
import tempfile
import threading
import time
from urllib.parse import urlsplit
from rtmp_test import certificate, generate, tool, state
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'support'))
from proxy_fixture import RecordingProxy
from completion_scan_test import scan_arguments
from native_budget_test import seed, usage, policy
USER,PASSWORD='owned-camera','owned-camera-pass'
RATES=[96000,88200,64000,48000,44100,32000,24000,22050,16000,12000,11025,8000,7350]

def media(muxer,root):
    tags=generate(muxer,root);video=[];audio=[];sps=pps=asc=None
    for kind,body,t in tags:
        if kind==9 and body[1]==0:
            extra=body[5:];length=(extra[4]&3)+1;at=6
            assert extra[5]&31==1
            n=int.from_bytes(extra[at:at+2],'big');at+=2;sps=extra[at:at+n];at+=n;assert extra[at]==1;at+=1
            n=int.from_bytes(extra[at:at+2],'big');at+=2;pps=extra[at:at+n]
        elif kind==9 and body[1]==1:
            at=5;units=[]
            while at<len(body):
                n=int.from_bytes(body[at:at+length],'big');at+=length;assert n>0 and at+n<=len(body);units.append(body[at:at+n]);at+=n
            video.append((t,units))
        elif kind==8 and body[0]>>4==10:
            if body[1]==0:asc=body[2:]
            elif body[1]==1:audio.append(body[2:])
    assert sps and pps and asc and video and audio
    bits=int.from_bytes(asc[:2],'big');frequency=RATES[(bits>>7)&15];channels=(bits>>3)&15;assert bits>>11==2
    encoded={}
    for name,codec in [('g711','pcm_alaw'),('mulaw','pcm_mulaw')]:
        path=root/(name+'.raw')
        tool(muxer,['-v','error','-nostdin','-n','-f','lavfi','-i','sine=frequency=440:sample_rate=8000','-t','4','-c:a',codec,'-f','alaw' if name=='g711' else 'mulaw',path])
        encoded[name]=path.read_bytes()
    return dict(sps=sps,pps=pps,asc=asc,video=video,audio=audio,frequency=frequency,channels=channels,g711=encoded)

def rtp(payload,sequence,timestamp,ssrc,body,marker=True):
    return struct.pack('>BBHII',0x80,payload|(128 if marker else 0),sequence&65535,timestamp&0xffffffff,ssrc)+body

def sender_report(ssrc,clock):return b'\x80\xc8\0\x06'+struct.pack('>IIIIII',ssrc,1000,0,clock&0xffffffff,0,0)
def bye(ssrc):return b'\x81\xcb\0\x01'+struct.pack('>I',ssrc)

class Source(socketserver.ThreadingTCPServer):
    allow_reuse_address=True;daemon_threads=True
    def __init__(self,assets,tls=None):
        self.assets,self.tls=assets,tls;self.requests=[];self.errors=[];self.lock=threading.Lock();self.connections=set();self.counter=None;self.plays=0
        super().__init__(('127.0.0.1',0),Handler);self.thread=threading.Thread(target=self.serve_forever,daemon=True);self.thread.start()
    def get_request(self):
        c,a=super().get_request();c.settimeout(10)
        if self.tls:
            try:
                c=self.tls.wrap_socket(c,server_side=True)
                if c.selected_alpn_protocol() is not None:raise RuntimeError('Binary RTSP channel negotiated HTTP ALPN')
            except Exception:c.close();raise
        with self.lock:self.connections.add(c)
        return c,a
    def url(self,mode='normal',host='127.0.0.1'):return f'{"rtsps" if self.tls else "rtsp"}://{host}:{self.server_address[1]}/{mode}'
    def close(self):
        self.shutdown()
        with self.lock:connections=list(self.connections)
        for c in connections:
            try:c.shutdown(socket.SHUT_RDWR)
            except OSError:pass
            c.close()
        self.server_close();self.thread.join(timeout=5)

class Handler(socketserver.BaseRequestHandler):
    def setup(self):
        self.request.settimeout(15);self.file=self.request.makefile('rb',buffering=0);self.write_lock=threading.Lock();self.stop=threading.Event();self.worker=None;self.nonce='owned-nonce-1';self.stale=False;self.session='owned-session';self.base=None;self.setups=[]
    def finish(self):
        self.stop.set()
        if self.worker:self.worker.join(timeout=2)
        self.file.close()
        with self.server.lock:self.server.connections.discard(self.request)
    def send(self,bytes_):
        with self.write_lock:
            for at in range(0,len(bytes_),97):self.request.sendall(bytes_[at:at+97])
    def readline(self):
        # One SSLSocket must never be used concurrently by the source writer and reader.
        # Unbuffered lines keep readiness inside the socket/TLS buffers instead of a hidden file buffer.
        while not self.stop.is_set():
            with self.write_lock:
                pending=self.request.pending() if hasattr(self.request,'pending') else 0
            if not pending and not select.select([self.request],[],[],.05)[0]:continue
            with self.write_lock:return self.file.readline(8193)
        return b''
    def response(self,cseq,status=200,headers=None,body=b''):
        values={'CSeq':str(cseq),'Content-Length':str(len(body)),**(headers or {})}
        message=f'RTSP/1.0 {status} Owned source\r\n'+''.join(f'{k}: {v}\r\n' for k,v in values.items())+'\r\n'
        self.send(message.encode()+body)
    def challenge(self,cseq,mode):
        if mode=='basic':value='Basic realm="owned-camera"'
        else:
            algorithm='SHA-256' if mode=='sha256' else 'MD5-sess' if mode=='digest-sess' else 'MD5'
            value=f'Digest realm="owned-camera", nonce="{self.nonce}", algorithm={algorithm}, qop="auth", opaque="owned-opaque"'+(', stale=true' if self.stale else '')
        self.response(cseq,401,{'WWW-Authenticate':value})
    def authorized(self,method,uri,headers,mode):
        value=headers.get('authorization','')
        if mode=='basic':return value=='Basic '+base64.b64encode(f'{USER}:{PASSWORD}'.encode()).decode()
        if not value.startswith('Digest '):return False
        fields={m[1]:m[2] or m[3] for m in re.finditer(r'([A-Za-z0-9_-]+)=(?:"([^"]*)"|([^,\s]+))',value[7:])}
        algo=fields.get('algorithm','MD5').upper();digest=hashlib.sha256 if algo.startswith('SHA-256') else hashlib.md5
        h=lambda x:digest(x.encode()).hexdigest()
        if fields.get('username')!=USER or fields.get('realm')!='owned-camera' or fields.get('nonce')!=self.nonce or fields.get('uri')!=uri:return False
        ha1=h(f'{USER}:owned-camera:{PASSWORD}')
        if algo.endswith('-SESS'):ha1=h(ha1+':'+self.nonce+':'+fields.get('cnonce',''))
        expected=h(ha1+':'+self.nonce+':'+fields.get('nc','')+':'+fields.get('cnonce','')+':auth:'+h(method+':'+uri))
        return fields.get('response')==expected and fields.get('qop')=='auth' and fields.get('opaque')=='owned-opaque'
    def tracks(self,mode):
        a=self.server.assets;vbase=0xffff0000 if mode=='wrap' else 0x12300000;abase=0xffffc000 if mode=='wrap' else 0x24500000
        tracks=[]
        if mode!='audio-only':tracks.append(dict(codec='video',payload=96,frequency=90000,base=vbase,ssrc=111,channel=0))
        if mode!='video-only':tracks.append(dict(codec='g711' if mode=='g711' else 'mulaw' if mode=='mulaw' else 'audio',payload=8 if mode=='g711' else 0 if mode=='mulaw' else 97,frequency=8000 if mode in ('g711','mulaw') else a['frequency'],base=abase,ssrc=222,channel=2 if tracks else 0))
        return tracks
    def description(self,mode,tracks):
        a=self.server.assets;lines=['v=0','s=Owned synthetic camera','t=0 0','a=control:*']
        for index,t in enumerate(tracks):
            if t['codec']=='video':
                lines+=['m=video 0 RTP/AVP 96','a=rtpmap:96 H264/90000','a=fmtp:96 packetization-mode=1;sprop-parameter-sets='+base64.b64encode(a['sps']).decode()+','+base64.b64encode(a['pps']).decode()]
            elif t['codec']=='audio':
                lines+=['m=audio 0 RTP/AVP 97',f'a=rtpmap:97 MPEG4-GENERIC/{a["frequency"]}/{a["channels"]}','a=fmtp:97 mode=AAC-hbr;sizelength=13;indexlength=3;indexdeltalength=3;config='+a['asc'].hex()]
            else:lines+=[f'm=audio 0 RTP/AVP {t["payload"]}',f'a=rtpmap:{t["payload"]} '+('PCMA' if t['codec']=='g711' else 'PCMU')+'/8000/1']
            lines+=['a=control:'+('rtsp://foreign.invalid/track' if mode=='foreign-control' else f'track{index}')]
        text='\r\n'.join(lines)+'\r\n'
        if mode=='bad-sdp':text=text.replace('H264','H265')
        if mode=='srtp':text=text.replace('RTP/AVP','RTP/SAVP')
        return text.encode()
    def packets(self,mode,tracks):
        a=self.server.assets;result=[]
        for index,t in enumerate(tracks):
            channel=t['channel'];payload=t['payload'];base=t['base'];ssrc=t['ssrc'];sequence=65530 if mode=='wrap' else 100+100*index
            frames=[]
            if t['codec']=='video':
                for frame,(ms,units) in enumerate(a['video']):
                    if mode=='stap' and frame==0:
                        body=b'\x78'+len(a['sps']).to_bytes(2,'big')+a['sps']+len(a['pps']).to_bytes(2,'big')+a['pps'];frames.append((ms,body,False))
                    for n,nal in enumerate(units):
                        last=n==len(units)-1
                        if len(nal)<=900:frames.append((ms,nal,last))
                        else:
                            chunks=[nal[i:i+899] for i in range(1,len(nal),899)]
                            for part,data in enumerate(chunks):frames.append((ms,bytes([(nal[0]&0xe0)|28,(nal[0]&31)|(0x80 if part==0 else 0)|(0x40 if part==len(chunks)-1 else 0)])+data,last and part==len(chunks)-1))
            elif t['codec']=='audio':
                step=2 if mode=='multi-au' else 1
                for i in range(0,len(a['audio']),step):
                    units=a['audio'][i:i+step];body=struct.pack('>H',16*len(units))+b''.join(struct.pack('>H',len(x)<<3) for x in units)+b''.join(units)
                    frames.append((i*1024*1000/a['frequency'],body,True))
            else:
                data=a['g711'][t['codec']]
                frames=[(i/8,data[i:i+160],True) for i in range(0,len(data),160)]
            repeats=40 if mode=='large' else 8 if mode=='no-clock' else 1
            ordinal=0
            for repeat in range(repeats):
                for ms,body,marker in frames:
                    if mode=='missing-audio' and t['codec']!='video':continue
                    timestamp=(base+round((ms+repeat*5000)*t['frequency']/1000))&0xffffffff
                    if mode=='bad-clock' and t['codec']=='video' and ordinal>20:timestamp=(timestamp-90000)&0xffffffff
                    wire=rtp(payload,sequence,timestamp,ssrc,body,marker)
                    if mode=='gap' and t['codec']=='video' and ordinal==3:sequence+=1;wire=rtp(payload,sequence,timestamp,ssrc,body,marker)
                    if mode=='bad-rtp' and ordinal==0:wire=bytes([0])+wire[1:]
                    if mode=='bad-aac' and t['codec']=='audio':wire=wire[:14]+b'\xff\xf8'+wire[16:]
                    result.append((ms+repeat*5000,channel,wire));sequence=(sequence+1)&65535;ordinal+=1
        return sorted(result,key=lambda p:(p[0],p[1]))
    def publish(self,mode,tracks):
        try:
            if mode=='sr-clock':
                for t in tracks:self.send(b'$'+bytes([t['channel']+1])+struct.pack('>H',28)+sender_report(t['ssrc'],t['base']))
            start=time.monotonic();pace=1 if mode in ('heartbeat','stale','fallback','native') else .025
            for i,(ms,channel,packet) in enumerate(self.packets(mode,tracks)):
                while time.monotonic()-start<ms/1000*pace:
                    if self.stop.wait(.005):return
                if self.stop.is_set():return
                frame=b'$'+bytes([channel])+struct.pack('>H',len(packet))+packet
                if mode=='truncated' and len(packet)>500:
                    self.send(frame[:-7]);self.request.shutdown(socket.SHUT_RDWR);return
                self.send(frame)
            for t in tracks:self.send(b'$'+bytes([t['channel']+1])+struct.pack('>H',8)+bye(t['ssrc']))
            if mode in ('missing-audio','no-clock'):self.request.shutdown(socket.SHUT_RDWR)
        except OSError:pass
        except Exception as e:self.server.errors.append(repr(e))
    def handle(self):
        try:
            while True:
                line=self.readline()
                if not line:return
                if len(line)>8192:raise ValueError('Owned request exceeds bound')
                method,uri,version=line.decode().strip().split(' ');assert version=='RTSP/1.0';headers={}
                while True:
                    line=self.readline()
                    if line==b'\r\n':break
                    if not line or len(line)>8192 or len(headers)>128:raise ValueError('Invalid owned request')
                    k,v=line.decode().split(':',1);headers[k.lower()]=v.strip()
                n=int(headers.get('content-length','0'));assert n<=32768
                if n:self.file.read(n)
                cseq=int(headers['cseq']);mode=urlsplit(uri).path.strip('/').split('/')[0];auth=mode in ('basic','digest','sha256','digest-sess','stale')
                accepted=not auth or self.authorized(method,uri,headers,mode)
                with self.server.lock:self.server.requests.append((method,mode,accepted))
                if not accepted:self.challenge(cseq,mode);continue
                if mode=='stale' and method=='GET_PARAMETER' and not self.stale:self.stale=True;self.nonce='owned-nonce-2';self.challenge(cseq,mode);continue
                if mode=='refused':self.response(cseq,404);continue
                if mode=='redirect':self.response(cseq,302,{'Location':'rtsp://foreign.invalid/live'});continue
                tracks=self.tracks(mode)
                if method=='DESCRIBE':
                    self.base=uri.rstrip('/')+'/';body=self.description(mode,tracks)
                    if mode=='bad-cseq':cseq+=1
                    if mode=='bad-length':self.response(cseq,headers={'Content-Length':'262145','Content-Type':'application/sdp'});continue
                    self.response(cseq,headers={'Content-Type':'application/sdp','Content-Base':self.base},body=body)
                elif method=='SETUP':
                    index=int(urlsplit(uri).path.rsplit('track',1)[1]);t=tracks[index];assert headers['transport']==f'RTP/AVP/TCP;unicast;interleaved={t["channel"]}-{t["channel"]+1}'
                    self.setups.append(index)
                    self.response(cseq,headers={'Session':('wrong' if mode=='bad-session' and len(self.setups)>1 else self.session)+';timeout=2','Transport':'RTP/AVP;unicast;client_port=8000-8001' if mode=='bad-transport' else headers['transport']})
                elif method=='PLAY':
                    assert len(self.setups)==len(tracks) and headers.get('session')==self.session
                    values={'Session':self.session}
                    if mode not in ('sr-clock','no-clock'):values['RTP-Info']=','.join(f'url={self.base}track{i};seq={100+100*i};rtptime={t["base"]}' for i,t in enumerate(tracks))
                    self.response(cseq,headers=values)
                    with self.server.lock:
                        self.server.plays+=1
                        if self.server.counter:
                            temp=self.server.counter.with_suffix('.tmp');temp.write_text(str(self.server.plays));os.replace(temp,self.server.counter)
                    self.worker=threading.Thread(target=self.publish,args=(mode,tracks),daemon=True);self.worker.start()
                elif method in ('GET_PARAMETER','OPTIONS'):
                    self.response(cseq,405 if mode=='fallback' and method=='GET_PARAMETER' else 200,{'Session':self.session})
                elif method=='TEARDOWN':self.response(cseq,headers={'Session':self.session});return
                else:self.response(cseq,405)
        except (OSError,EOFError):pass
        except Exception as e:self.server.errors.append(repr(e))


def exercise(cli,muxer,scanner):
    probe=muxer.with_name('ffprobe.exe' if os.name=='nt' else 'ffprobe')
    with tempfile.TemporaryDirectory(prefix='maskpilot-rtsp-') as tmp:
        root=Path(tmp).resolve();assets=media(muxer,root);source=Source(assets);ca,tls=certificate(root);tls.set_alpn_protocols(['h2']);secure=Source(assets,tls)
        try:
            def call(label,mode='normal',success=True,options=(),prefix=(),env=None,url=None,resume=None,decode=True,tracks=frozenset(('audio','video'))):
                out,data=root/label/'record.flv',root/label/'data';command=[cli,*prefix]
                command+=['--resume',resume,data] if resume else [url or source.url(mode),out,data,'--live-rtsp']
                r=subprocess.run(list(map(str,[*command,*options])),capture_output=True,timeout=50,env=env)
                assert (r.returncode==0)==success,(label,r.returncode,r.stdout[-1200:],r.stderr[-1600:],source.errors,secure.errors,source.requests[-8:],secure.requests[-8:])
                if success and decode:
                    tool(muxer,['-v','error','-err_detect','explode','-i',out,'-f','null','-'])
                    streams=json.loads(tool(probe,['-v','error','-show_entries','stream=codec_type,codec_name,start_time','-of','json',out]))['streams']
                    assert {x['codec_type'] for x in streams}==tracks,(label,streams)
                    if mode in ('normal','sr-clock','multi-au','stap','wrap') and not options:
                        assert abs(float(streams[0]['start_time'])-float(streams[1]['start_time']))<.05,(label,streams)
                    assert state(data)['state']==9 and state(data)['live_format']==1
                elif not success:assert not out.exists(),label
                return out,data,r
            for mode in ['normal','multi-au','stap','sr-clock','wrap','g711','mulaw']:call(mode,mode)
            call('audio-only','audio-only',tracks={'audio'});call('video-only','video-only',tracks={'video'});call('size','large',options=['--live-max-bytes','1048576'])
            print('PASS real RTSP AVC/AAC/G711, FU-A/STAP-A/multi-AU, RTP-Info/SR clocks, wraps and complete size bound',flush=True)
            for mode in ['basic','digest','sha256','digest-sess']:
                call(mode,mode,options=['--rtsp-user',USER,'--rtsp-password',PASSWORD])
                call('wrong-'+mode,mode,False,options=['--rtsp-user',USER,'--rtsp-password','wrong'])
            call('heartbeat','heartbeat',options=['--live-duration','3'])
            call('fallback','fallback',options=['--live-duration','3'])
            call('stale','stale',options=['--live-duration','3','--rtsp-user',USER,'--rtsp-password',PASSWORD])
            assert sum(m=='GET_PARAMETER' and mode=='heartbeat' for m,mode,_ in source.requests)>=2
            assert any(m=='OPTIONS' and mode=='fallback' for m,mode,_ in source.requests)
            print('PASS source Basic/MD5/SHA256/sess auth, wrong login refusal, keepalive/fallback/stale refresh',flush=True)
            env=os.environ.copy();env['MASKPILOT_STREAM_CA_BUNDLE']=str(ca)
            call('tls',url=secure.url(),env=env)
            before=len(secure.requests);call('untrusted',url=secure.url(),success=False);assert len(secure.requests)==before
            for kind in ['http','socks5']:
                proxy=RecordingProxy(kind,'owned-user','owned-password',mappings={'rtsp.invalid':'127.0.0.1'})
                options=['--proxy',proxy.url(),'--proxy-user','owned-user','--proxy-password','owned-password']
                try:
                    call('proxy-'+kind,url=source.url(host='rtsp.invalid'),options=options)
                    call('tls-proxy-'+kind,url=secure.url(),options=options,env=env)
                    before_tls=len(secure.requests);call('wrong-tls-host-'+kind,url=secure.url(host='rtsp.invalid'),options=options,env=env,success=False);assert len(secure.requests)==before_tls
                    before=len(source.requests);call('wrong-proxy-'+kind,success=False,options=options[:-1]+['wrong']);assert len(source.requests)==before
                    assert proxy.state['auth_accepted'] and any('rtsp.invalid' in str(x) for x in proxy.state['destinations'])
                finally:proxy.close()
            print('PASS RTSP/TLS and selected authenticated HTTP/SOCKS remote DNS without direct fallback',flush=True)
            for mode in ['refused','redirect','srtp','bad-sdp','foreign-control','bad-transport','bad-session','bad-cseq','bad-length','bad-rtp','gap','truncated','missing-audio','bad-clock','bad-aac','no-clock']:
                call(mode,mode,False)
            call('http-authority',success=False,options=['--cookie','private'])
            for index,url in enumerate(['rtsp://user:pass@127.0.0.1/live','rtsp://127.0.0.1/live%0a','rtsp://127.0.0.1/live#fragment']):call('url-'+str(index),url=url,success=False)
            record=root/'scan/result.json';call('scan',success=False,prefix=scan_arguments(scanner,'reject',record,root/'scan/record.flv'));assert record.exists()
            data=root/'budget/data';seed(cli,data,16384);call('budget',success=False);assert usage(data)==(16384,16384) and state(data)['state']==17
            policy(data,1048576);call('budget',resume=state(data)['id'])
            data=root/'rate/data';seed(cli,data,0)
            with contextlib.closing(__import__('sqlite3').connect(data/'tasks.db')) as db:db.execute('UPDATE download_queues SET download_limit=16384');db.commit()
            started=time.monotonic();call('rate','large',options=['--live-duration','2']);assert 1.7<=time.monotonic()-started<10
            print('PASS invalid metadata/packets/clocks/transport, scanner and quota/rate stops without incomplete publication',flush=True)
            _,data,_=call('paused','digest',options=['--paused','--rtsp-user',USER,'--rtsp-password',PASSWORD],decode=False)
            raw=(data/'tasks.db').read_bytes();assert PASSWORD.encode() not in raw and base64.b64encode(f'{USER}:{PASSWORD}'.encode()) not in raw and state(data)['origin_auth_required']==1
            before=len(source.requests);call('paused',resume=state(data)['id'],success=False);assert len(source.requests)==before
            private=os.environ.copy();private['OWNED_RTSP_USER']=USER;private['OWNED_RTSP_PASS']=PASSWORD
            call('paused',resume=state(data)['id'],env=private,options=['--rtsp-user-env','OWNED_RTSP_USER','--rtsp-password-env','OWNED_RTSP_PASS'])
            assert not source.errors and not secure.errors,(source.errors,secure.errors)
            print('PASS persisted auth requirement/reentry with no stored source secrets',flush=True)
        finally:source.close();secure.close()

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--cli',type=Path);p.add_argument('--muxer',required=True,type=Path);p.add_argument('--scanner',type=Path);p.add_argument('--serve',action='store_true');p.add_argument('--counter',type=Path);o=p.parse_args()
    if o.serve:
        with tempfile.TemporaryDirectory(prefix='maskpilot-rtsp-native-') as tmp:
            source=Source(media(o.muxer.resolve(),Path(tmp).resolve()));source.counter=o.counter
            try:print(json.dumps({'url':source.url('native')}),flush=True);sys.stdin.buffer.read()
            finally:source.close()
    else:
        assert o.cli and o.scanner;exercise(o.cli.resolve(),o.muxer.resolve(),o.scanner.resolve())
