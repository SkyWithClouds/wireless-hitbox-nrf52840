const FRAME=64, PAYLOAD=58;
export class HitboxHID extends EventTarget {
  device=null; seq=0; pending=new Map(); info=null;
  async connect() {
    if(!navigator.hid) throw new Error('此浏览器不支持 WebHID，请使用最新版 Chrome 或 Edge');
    const devices=await navigator.hid.requestDevice({filters:[{usagePage:0xff00}]});
    if(!devices.length) return false;
    this.device=devices[0]; await this.device.open(); this.device.addEventListener('inputreport',e=>this.#input(e));
    this.info=await this.command(1); return true;
  }
  #input(e) {
    const bytes=new Uint8Array(e.data.buffer,e.data.byteOffset,e.data.byteLength);
    if(bytes.length<FRAME)return;
    const seq=bytes[1], pending=this.pending.get(seq);
    if(bytes[0]===0x84){const len=bytes[4]|bytes[5]<<8;this.dispatchEvent(new CustomEvent('monitor',{detail:{cmd:bytes[0],seq,status:bytes[2],payload:bytes.slice(6,6+len)}}));}
    if(!pending)return;
    const len=bytes[4]|bytes[5]<<8;
    const response={cmd:bytes[0],seq,status:bytes[2],payload:bytes.slice(6,6+len)};
    if(pending.stream){pending.resolve(response);return;}
    clearTimeout(pending.timer);this.pending.delete(seq);pending.resolve(response);
  }
  async command(cmd,payload=new Uint8Array(),offset=0) {
    if(!this.device?.opened) throw new Error('尚未连接设备');
    const seq=this.seq++&255, frame=new Uint8Array(FRAME), view=new DataView(frame.buffer);
    frame[0]=cmd;frame[1]=seq;view.setUint16(2,offset,true);view.setUint16(4,payload.length,true);frame.set(payload,6);
    const promise=new Promise((resolve,reject)=>{const timer=setTimeout(()=>{this.pending.delete(seq);reject(new Error('设备响应超时'));},1500);this.pending.set(seq,{resolve,reject,timer});});
    await this.device.sendReport(0,frame); const response=await promise;
    if(response.status) throw new Error(`设备返回状态 ${response.status}`);
    return response.payload;
  }
  async readConfig() {
    const total=256+new DataView(this.info.buffer,this.info.byteOffset,this.info.byteLength).getUint16(12,true),result=[]; for(let offset=0;offset<total;offset+=58){
      const n=Math.min(58,total-offset), p=new Uint8Array(4);new DataView(p.buffer).setUint16(0,offset,true);new DataView(p.buffer).setUint16(2,n,true);
      const chunk=await this.command(2,p);result.push(...chunk);
    } return new Uint8Array(result);
  }
  async writeConfig(payload) {
    const begin=new Uint8Array(7),v=new DataView(begin.buffer);begin[0]=0;v.setUint16(1,payload.length,true);
    let crc=0xffffffff;for(const b of payload){crc^=b;for(let i=0;i<8;i++)crc=(crc>>>1)^((-(crc&1))&0xedb88320);}v.setUint32(3,(~crc)>>>0,true);
    await this.command(3,begin);
    for(let offset=0;offset<payload.length;offset+=54){const n=Math.min(54,payload.length-offset),chunk=new Uint8Array(4+n),cv=new DataView(chunk.buffer);chunk[0]=1;cv.setUint16(1,offset,true);chunk[3]=n;chunk.set(payload.subarray(offset,offset+n),4);await this.command(3,chunk);}
    await this.command(3,Uint8Array.of(2));
  }
  async rebootUF2(){const p=new Uint8Array(4);new DataView(p.buffer).setUint32(0,0x57424842,true);await this.command(5,p);}
  async erase(){const p=new Uint8Array(4);new DataView(p.buffer).setUint32(0,0x45524153,true);await this.command(6,p);}
  async monitor(enable){await this.command(4,Uint8Array.of(enable?1:0));}
  async disconnect(){if(this.device?.opened)await this.device.close();this.device=null;}
}
