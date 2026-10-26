// Optional full-browser regression. Install Playwright; BROWSER_PATH may select Chrome.
const {chromium}=require(process.env.PLAYWRIGHT_MODULE||'playwright');
const http=require('node:http'),fs=require('node:fs'),path=require('node:path'),assert=require('node:assert/strict');
const html=fs.readFileSync(path.join(__dirname,'../web/index.html'));
const server=http.createServer((req,res)=>{res.setHeader('Content-Type','text/html; charset=utf-8');res.end(html);});
(async()=>{
 await new Promise(resolve=>server.listen(0,'127.0.0.1',resolve));
 const browser=await chromium.launch({headless:true,...(process.env.BROWSER_PATH?{executablePath:process.env.BROWSER_PATH}:{})});
 try{
  const page=await browser.newPage({viewport:{width:390,height:844}});
  const errors=[];page.on('pageerror',error=>errors.push(error.message));
  let configured=false,passwordRequired=true,loggedIn=false,scanFailure=false,password='',lastSetup=null;
  const snapshot={version:'1.0.3',observed:{mode:'heat',inlet_centiC:2850,outlet_centiC:3100,water_target_centiC:3150,preset:'eco'},data_fresh:true,writable:false,writes_enabled:false,phase:0,result:0};
  await page.route('**/api/**',async route=>{
   const request=route.request(),url=new URL(request.url()),body=request.postDataJSON();let result={},status=200;
   if(url.pathname==='/api/info')result={configured,password_required:passwordRequired,setup_allowed:!configured,hostname:'haier-test',version:'1.0.3'};
   else if(url.pathname==='/api/wifi/networks')result={scanning:false,ready:!scanFailure,error:scanFailure?1:0,networks:[{ssid:'Home',secured:true,rssi:-45},{ssid:'Guest',secured:false,rssi:-60}]};
   else if(url.pathname==='/api/setup'){lastSetup=body;password=body.password;configured=true;passwordRequired=!!password;}
   else if(url.pathname==='/api/session'){if(passwordRequired&&!loggedIn){status=401;result={error:'Log in again'};}else result={csrf:'test'};}
   else if(url.pathname==='/api/status')result=snapshot;
   else if(url.pathname==='/api/login'){if(body.password===password){loggedIn=true;result={csrf:'test',token:'token'};}else{status=401;result={error:'Incorrect password'};}}
   else if(url.pathname==='/api/settings/password'){password=body.password;passwordRequired=!!password;loggedIn=false;}
   await route.fulfill({status,contentType:'application/json',body:JSON.stringify(result)});
  });
  const address='http://127.0.0.1:'+server.address().port;
  await page.goto(address);await page.locator('#setup-network option[value="Home"]').waitFor({state:'attached'});
  assert.equal(await page.title(),'Haier Super Aqua');
  assert.equal(await page.locator('header').innerText(),'Haier Super Aqua');
  assert.equal(await page.locator('footer').count(),0);
  assert.equal(await page.locator('#setup-ssid').isVisible(),false);
  assert.equal(await page.locator('#setup-password').getAttribute('minlength'),null);
  assert.equal(await page.locator('#setup-password').getAttribute('required'),null);
  await page.selectOption('#setup-network','Home');await page.fill('#setup-wifi','test-wifi-password');
  if(process.env.SCREENSHOT_DIR){fs.mkdirSync(process.env.SCREENSHOT_DIR,{recursive:true});await page.screenshot({path:path.join(process.env.SCREENSHOT_DIR,'setup.png'),fullPage:true});}
  await page.locator('#setup-form button:not([type="button"])').click();await page.locator('#connecting').waitFor({state:'visible'});
  assert.deepEqual(lastSetup,{ssid:'Home',wifi_password:'test-wifi-password',password:''});
  await page.reload();await page.locator('#dashboard').waitFor({state:'visible'});
  assert.equal(await page.locator('#login').isVisible(),false);
  assert.equal(await page.locator('#logout').isVisible(),false);
  if(process.env.SCREENSHOT_DIR)await page.screenshot({path:path.join(process.env.SCREENSHOT_DIR,'dashboard.png'),fullPage:true});
  await page.locator('#settings summary').first().click();await page.locator('#wifi-network option[value="Home"]').waitFor({state:'attached'});
  await page.check('#wifi-hidden');assert.equal(await page.locator('#wifi-ssid').isVisible(),true);
  await page.fill('#new-password','x');await page.locator('#device-password-form button').click();await page.locator('#login').waitFor({state:'visible'});
  await page.fill('#password','x');await page.locator('#login-form button').click();await page.locator('#dashboard').waitFor({state:'visible'});
  await page.fill('#new-password','');await page.locator('#device-password-form button').click();await page.locator('#dashboard').waitFor({state:'visible'});
  await page.waitForFunction(()=>document.getElementById('logout').hidden);
  configured=false;passwordRequired=true;loggedIn=false;
  await page.reload();await page.locator('#setup-network option[value="Home"]').waitFor({state:'attached'});
  await page.check('#setup-hidden');await page.fill('#setup-ssid','Hidden Home');await page.fill('#setup-wifi','test-wifi-password');await page.fill('#setup-password','a');
  await page.locator('#setup-form button:not([type="button"])').click();await page.locator('#connecting').waitFor({state:'visible'});
  assert.equal(lastSetup.ssid,'Hidden Home');assert.equal(lastSetup.password,'a');
  configured=false;scanFailure=true;await page.reload();await page.waitForFunction(()=>document.getElementById('setup-scan-status').textContent.includes('Scan failed'));
  scanFailure=false;await page.click('#setup-refresh');await page.locator('#setup-network option[value="Guest"]').waitFor({state:'attached'});
  await page.selectOption('#setup-network','Guest');assert.equal(await page.locator('#setup-wifi').isVisible(),false);
  assert.deepEqual(errors,[]);
  console.log('Real browser: branding, visible/hidden Wi-Fi, scan retry, blank and one-character passwords, automatic no-password access, and password changes passed');
 }finally{await browser.close();server.close();}
})().catch(error=>{console.error(error);server.close();process.exitCode=1;});
