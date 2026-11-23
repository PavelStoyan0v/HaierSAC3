// Exercise the actual embedded UI script without a device or external packages.
const fs=require('node:fs'), vm=require('node:vm'), assert=require('node:assert/strict');
const source=fs.readFileSync(require('node:path').join(__dirname,'../web/index.html'),'utf8').split('<script>')[1].split('</script>')[0];
const nodes=new Map();
function element(){return {value:'',hidden:true,textContent:'',className:'',disabled:false,checked:false,dataset:{},files:[],children:[],replaceChildren(){this.children=[];},appendChild(child){this.children.push(child);}};}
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
 assert.equal(node('mode').textContent,'HEAT');assert.equal(node('preset').textContent,'ECO');
 assert.equal(node('target-form').hidden,false);assert.equal(node('target-off-note').hidden,true);
 assert(!calls.some(c=>c.options.method==='POST')); // loading never controls the pump
 context.snapshot=snapshot;
 vm.runInContext("update({...snapshot,observed:{...snapshot.observed,mode:'off'}})",context);
 assert.equal(node('mode').textContent,'OFF');assert.equal(node('target-form').hidden,true);assert.equal(node('target-off-note').hidden,false);
 vm.runInContext('update({...snapshot, observed:{...snapshot.observed,inlet_centiC:null,outlet_centiC:null},data_fresh:false,writable:false})',context);
 assert.equal(node('inlet').textContent,'—');assert.equal(control[0].disabled,true);
 fail=true;await vm.runInContext('poll()',context);
 assert.equal(node('mode').textContent,'Unavailable');assert.equal(node('inlet').textContent,'—');assert.equal(control[0].disabled,true);
 fail=false;context.document.hidden=true;const count=calls.length;await vm.runInContext('poll()',context);assert.equal(calls.length,count);
 context.document.hidden=false;
 vm.runInContext('update(snapshot)',context);
 await vm.runInContext("command('heat_setpoint',31.5)",context);
 const command=calls.at(-1);assert.equal(command.path,'/api/command');assert.equal(command.options.headers['X-CSRF-Token'],'test');
 assert.deepEqual(JSON.parse(command.options.body),{control:'heat_setpoint',value:31.5});assert.match(node('message').textContent,/waiting for confirmation/);
 vm.runInContext('update({...snapshot,phase:0,result:2,confirmed:2})',context);
 assert.equal(node('message').textContent,'Confirmed');assert.equal(node('message').className,'ok');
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
 vm.runInContext("update({...snapshot,tailscale:{enabled:false,state:'waiting_for_wifi',ip:'',has_key:false}})",context);
 assert.equal(node('tailscale-status').textContent,'waiting for wifi');
 node('tailscale-enabled').checked=true;
 vm.runInContext("update({...snapshot,tailscale:{enabled:false,state:'disabled',ip:'',has_key:false}})",context);
 assert.equal(node('tailscale-enabled').checked,true); // polling never overwrites edits
 vm.runInContext("update({...snapshot,tailscale:{enabled:true,state:'connected',ip:'100.64.1.2',has_key:true}})",context);
 assert.equal(node('tailscale-address').href,'http://100.64.1.2');
 assert.equal(node('tailscale-address').hidden,false);
 context.fetch=async()=>({ok:false,status:403,json:async()=>({error:'Configure Tailscale from the local network'})});
 node('tailscale-key').value='test-placeholder';
 node('tailscale-form').onsubmit({preventDefault(){}}); await tick(); await tick();
 assert.match(node('tailscale-status').textContent,/Not saved: Configure Tailscale/);
 assert.equal(node('tailscale-key').value,'test-placeholder');
 context.fetch=async()=>({ok:true,status:200,json:async()=>({accepted:true})});
 node('tailscale-form').onsubmit({preventDefault(){}}); await tick(); await tick();
 assert.match(node('tailscale-status').textContent,/Saved. Restarting/);
 assert.equal(node('tailscale-key').value,'');
 vm.runInContext("update({...snapshot,tailscale:{enabled:true,has_key:true,state:'connected',ip:'100.64.1.2',preferred_peers:['','','',''],peer_slots:[{name:'Phone',ip:'100.66.97.119',online:true,preferred:false}]}})",context);
 assert.equal(node('tailscale-peers-form').hidden,false);
 assert.match(node('tailscale-slots').children[0].textContent,/Phone.*Online.*Automatic/);
 node('tailscale-peer-0').value='100.66.97.119';
 vm.runInContext("update({...snapshot,tailscale:{enabled:true,has_key:true,state:'connected',ip:'100.64.1.2',preferred_peers:['','','',''],peer_slots:[]}})",context);
 assert.equal(node('tailscale-peer-0').value,'100.66.97.119'); // polling preserves edits
 node('tailscale-peer-1').value='100.66.97.119';
 node('tailscale-peers-form').onsubmit({preventDefault(){}});await tick();await tick();
 assert.match(node('tailscale-peers-result').textContent,/only once/);
 node('tailscale-peer-1').value='';let peerBody;
 context.fetch=async(path,options)=>{peerBody=JSON.parse(options.body);return {ok:true,status:200,json:async()=>({accepted:true})};};
 node('tailscale-peers-form').onsubmit({preventDefault(){}});await tick();await tick();
 assert.deepEqual(peerBody,{preferred_peers:['100.66.97.119','','','']});
 assert.match(node('tailscale-peers-result').textContent,/Saved. Restarting/);
 console.log('Embedded UI: stale/disconnected readings, gating, background polling, CSRF, Tailscale status and no command retries passed');
})().catch(error=>{console.error(error);process.exitCode=1;});
