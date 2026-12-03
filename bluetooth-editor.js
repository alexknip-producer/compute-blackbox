// SPDX-License-Identifier: GPL-3.0-only
// COMPUTE Editor GATT. The value carries raw editor bodies, outside MIDI.
import {identityFromText} from "./pxota.js?v=m9-ble-editor-01";

const service="77cc0001-b177-4cb0-9e45-e681bd6a9c01";
const characteristic="77cc0002-b177-4cb0-9e45-e681bd6a9c01";
export const bluetoothHelp="Web Bluetooth requires HTTPS and Chrome or Edge on Windows, or Chrome on Android.";
const message="Bluetooth disconnected · reconnect";
const allowed=new Set([5,9,12,35,36,37,38,39,40,41,42,50]);

function within(promise,ms,reason) {
  let timer;
  return Promise.race([promise,new Promise((_,reject)=>{
    timer=setTimeout(()=>reject(new Error(reason)),ms);
  })]).finally(()=>clearTimeout(timer));
}

export async function connectBluetooth(disconnected) {
  if (!navigator.bluetooth) throw new Error(bluetoothHelp);
  const pedal=await navigator.bluetooth.requestDevice({
    filters:[{namePrefix:"COMPUTE-"}],optionalServices:[service]
  });
  let io,serial=0,pending=null,closed=false,ready=false,chunk=14;
  function lost() {
    if (closed) return;
    closed=true;
    pending?.reject(new Error(message));
    io?.removeEventListener("characteristicvaluechanged",receive);
    pedal.removeEventListener("gattserverdisconnected",lost);
    if (ready) disconnected(pedal);
  }
  function disconnect() {
    lost();
    pedal.gatt.disconnect();
  }
  function receive({target:{value}}) {
    if (!pending || value.byteLength<=6 || value.getUint32(0,true)!==serial) return;
    const offset=value.getUint8(4), total=value.getUint8(5), end=offset+value.byteLength-6;
    if (!offset) pending.received=0;
    if (!total || total>140 || end>total || offset!==pending.received ||
        (offset && total!==pending.total)) return;
    pending.total=total;
    pending.bytes.set(new Uint8Array(value.buffer,value.byteOffset+6,value.byteLength-6),offset);
    pending.received=end;
    if (end===total) pending.resolve(pending.bytes.slice(0,total));
  }
  async function request(body,timeout) {
    if (closed || !pedal.gatt.connected) throw new Error(message);
    if (pending) throw new Error("Bluetooth editor busy");
    if (body.length>80) throw new Error("Editor request exceeds Bluetooth limit");
    if (++serial>0xffffffff) {disconnect();throw new Error(message);}
    let resolve,reject;
    const response=new Promise((ok,fail)=>{resolve=ok;reject=fail;});
    response.catch(()=>{}); // A disconnect may precede the write acknowledgement.
    pending={resolve,reject,bytes:new Uint8Array(140),received:0};
    try {
      for (let attempt=0;attempt<2;++attempt) {
        for (let pos=0;pos<body.length;pos+=chunk) {
          const fragment=new Uint8Array(6+Math.min(chunk,body.length-pos));
          new DataView(fragment.buffer).setUint32(0,serial,true);
          fragment[4]=pos;fragment[5]=body.length;
          fragment.set(body.subarray(pos,pos+chunk),6);
          await within(io.writeValueWithResponse(fragment),5000,"Bluetooth write timed out");
        }
        try {return await within(response,timeout,"Bluetooth reply timed out");}
        catch(error) {if (attempt || closed || error.message!=="Bluetooth reply timed out") throw error;}
      }
    } catch(error) {disconnect();throw error;}
    finally {pending=null;}
  }
  try {
    pedal.addEventListener("gattserverdisconnected",lost);
    const connecting=pedal.gatt.connect().then(server=>{
      if (closed) {server.disconnect();throw new Error(message);}
      return server;
    });
    const server=await within(connecting,20000,"Bluetooth connection timed out");
    const gatt=await within(server.getPrimaryService(service),10000,"Editor service discovery timed out");
    io=await within(gatt.getCharacteristic(characteristic),10000,"Editor characteristic discovery timed out");
    io.addEventListener("characteristicvaluechanged",receive);
    await within(io.startNotifications(),30000,"Bluetooth pairing timed out");
    const identity=await request(Uint8Array.of(0),2000);
    const id=identityFromText(new TextDecoder().decode(identity.subarray(2)));
    if (identity[0] || !id || id.text!=="BlackBox_972") throw new Error("Unexpected COMPUTE editor identity");
    chunk=Math.max(14,Math.min(80,identity[1]-6));
    const link={
      get lost(){return closed;},close(){}, // Per-command lease, owned by this connection.
      async exchange(header,data,timeout) {
        if (!allowed.has(header[0])) throw new Error("This operation requires USB.");
        const reply=await request(Uint8Array.from([...header,...data]),timeout);
        if (reply.length<8 || !header.every((b,i)=>reply[i]===b)) throw new Error("Invalid Bluetooth editor reply");
        return reply.subarray(7);
      }
    };
    ready=true;
    return {device:{id,name:pedal.name,transport:"Bluetooth",inputId:pedal.id,outputId:pedal.id},link,disconnect};
  } catch(error) {
    disconnect();
    if (error.name==="NotFoundError") throw new Error("Editor service unavailable. Select Device mode on a pedal running m9-ble-editor-01.");
    throw error;
  }
}
