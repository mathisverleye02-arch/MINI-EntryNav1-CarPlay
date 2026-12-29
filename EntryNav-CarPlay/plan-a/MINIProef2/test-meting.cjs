const fs = require('node:fs'), vm = require('node:vm'), assert = require('node:assert/strict');
const html = fs.readFileSync(__dirname+'/Meting.html','utf8');
const fields = {};
function element(){return {value:'',append(){},replaceChildren(){},pause(){}}}
for(const [,id] of html.matchAll(/id="([^"]+)"/g))fields[id]=element();
const document = {getElementById:id=>fields[id], createElement:element,addEventListener(){}};
vm.runInNewContext(html.split('<script>')[1].split('</script>')[0],{document});
fields.video.duration=21;
function at(time,id){fields.video.currentTime=time; fields[id].onclick()}
for(const delay of [0.2,0.1,0.4,0.3]){
  at(2,'phone');at(2+delay,'mini');fields.save.onclick();
}
assert.equal(fields.median.textContent,'+250.0 ms');
at(2,'start');at(12,'end');fields.screen.value='MINI';
for(const count of [0,1,25,300]){
  fields.count.value=String(count);fields.count.oninput();
  assert.ok(fields.rate.textContent.includes('MINI '+(count/10).toFixed(2)+' wissels/s'));
}
at(1,'end');assert.match(fields.rate.textContent,/Einde moet/);
console.log('OK: 250 ms, 0 / 0.1 / 2.5 / 30 fps en omgekeerd interval');
