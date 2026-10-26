// Exercise the actual embedded UI script without a device or external packages.
const fs=require('node:fs'), vm=require('node:vm'), assert=require('node:assert/strict');
const source=fs.readFileSync(require('node:path').join(__dirname,'../web/index.html'),'utf8').split('<script>')[1].split('</script>')[0];
const nodes=new Map();
function element(){return {value:'',hidden:true,textContent:'',className:'',disabled:false,checked:false,files:[],children:[],replaceChildren(){this.children=[];},appendChild(child){this.children.push(child);}};}
function node(id){if(!nodes.has(id))nodes.set(id,element());return nodes.get(id);}
const control=[node('control1'),node('control2')];
const calls=[];let fail=false;
const snapshot={observed:{mode:'heat',inlet_centiC:2850,outlet_centiC:3100,water_target_centiC:3150,preset:'eco'},data_fresh:true,writable:true,writes_enabled:true,phase:0,result:2,confirmed:1,failed:0};
const context=vm.createContext({console,AbortController,clearTimeout:()=>{},document:{hidden:false,getElementById:node,createElement:()=>element(),querySelectorAll:()=>control,addEventListener:()=>{},activeElement:null},confirm:()=>true,setInterval:()=>{},setTimeout:()=>{},Blob,URL,
 fetch:async(path,options)=>{calls.push({path,options});if(fail)throw Error('Connection lost');return {ok:true,status:200,json:async()=>path==='/api/info'?{configured:true,hostname:'haier-test',version:'1.0.0'}:path==='/api/session'?{csrf:'test'}:snapshot};}});
vm.runInContext(source,context);
async function tick(){await new Promise(resolve=>setImmediate(resolve));}
(async()=>{
 await tick();await tick();
 assert.equal(node('inlet').textContent,'28.5');assert.equal(control[0].disabled,false);
 assert(!calls.some(c=>c.options.method==='POST')); // loading never controls the pump
 context.snapshot=snapshot;
 vm.runInContext('update({...snapshot, observed:{...snapshot.observed,inlet_centiC:null,outlet_centiC:null},data_fresh:false,writable:false})',context);
 assert.equal(node('inlet').textContent,'—');assert.equal(control[0].disabled,true);
 fail=true;await vm.runInContext('poll()',context);
 assert.equal(node('mode').textContent,'Unavailable');assert.equal(node('inlet').textContent,'—');assert.equal(control[0].disabled,true);
 fail=false;context.document.hidden=true;const count=calls.length;await vm.runInContext('poll()',context);assert.equal(calls.length,count);
 context.document.hidden=false;
 await vm.runInContext("command('heat_setpoint',31.5)",context);
 const command=calls.at(-1);assert.equal(command.path,'/api/command');assert.equal(command.options.headers['X-CSRF-Token'],'test');
 assert.deepEqual(JSON.parse(command.options.body),{control:'heat_setpoint',value:31.5});assert.match(node('message').textContent,/waiting for confirmation/);
 assert.equal(calls.filter(c=>c.path==='/api/command').length,1);
 context.fetch=async path=>({ok:true,status:200,json:async()=>path==='/api/wifi/networks'?{scanning:false,ready:true,error:0,networks:[{ssid:'Home',secured:true},{ssid:'Guest',secured:false}]}:{configured:false,setup_allowed:true,hostname:'haier-test',version:'1.0.3'}});
 await vm.runInContext('init()',context);
 assert.equal(node('setup').hidden,false);assert.equal(node('unconfigured').hidden,true);
 assert.equal(node('setup-network').children[1].textContent,'Home');assert.equal(node('setup-ssid').disabled,true);
 node('setup-network').value='Home';vm.runInContext("updateNetworkFields('setup')",context);assert.equal(node('setup-wifi').required,true);
 node('setup-hidden').checked=true;vm.runInContext("updateNetworkFields('setup')",context);assert.equal(node('setup-ssid').disabled,false);assert.equal(node('setup-ssid').required,true);assert.equal(node('setup-network-row').hidden,true);
 node('setup-hidden').checked=false;vm.runInContext("updateNetworkFields('setup')",context);assert.equal(node('setup-network-row').hidden,false);
 context.fetch=async path=>({ok:true,status:200,json:async()=>path==='/api/info'?{configured:true,password_required:false,hostname:'haier-test'}:path==='/api/session'?{csrf:'password-free'}:snapshot});
 await vm.runInContext('init()',context);assert.equal(node('dashboard').hidden,false);assert.equal(node('logout').hidden,true);
 console.log('Embedded UI: stale/disconnected readings, gating, background polling, CSRF and no command retries passed');
})().catch(error=>{console.error(error);process.exitCode=1;});
