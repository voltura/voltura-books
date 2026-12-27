// Exercise the production bridge with controlled content/layout promises.
// No browser, windows, network, or elapsed-time assumptions.
const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict');
const html=fs.readFileSync(process.argv[2],'utf8');
const source=html.slice(html.indexOf("'use strict';"),html.lastIndexOf('</script>'));
const messages=[],frames=[];
const context=vm.createContext({
  chrome:{webview:{postMessage:value=>messages.push(value),addEventListener(event,handler){this[event]=handler;}}},
  document:{addEventListener(){}},window:{addEventListener(event,handler){this[event]=handler;}},
  requestAnimationFrame:callback=>frames.push(callback),innerWidth:800,innerHeight:600,
});
vm.runInContext(source,context);
async function flush(){for(let i=0;i<30;i++){await Promise.resolve();for(const callback of frames.splice(0))callback();}}
async function run(){
  const node=(localName,values)=>({localName,attributes:Object.entries(values).map(([name,value])=>({name,value})),
    removeAttribute(name){this.attributes=this.attributes.filter(attribute=>attribute.name!==name);}});
  const svgImage=node('image',{'href':'data:image/png;base64,AAAA','xlink:href':'DATA:IMAGE/PNG;BASE64,BBBB','onload':'bad()'});
  const unsafeSvgImage=node('image',{'href':'https://example.invalid/picture.png'});
  const linkedText=node('a',{'href':'data:image/png;base64,CCCC'});
  const bitmap=node('img',{'src':'data:image/jpeg;base64,DDDD','poster':'javascript:bad()'});
  const removed={remove(){this.wasRemoved=true;}};
  context.testRendered={querySelectorAll(selector){return selector==='*'?[svgImage,unsafeSvgImage,linkedText,bitmap]:[removed];}};
  vm.runInContext('sanitizeRenderedDocument(testRendered)',context);
  assert.equal(removed.wasRemoved,true,'active document elements are removed');
  assert.deepEqual(svgImage.attributes.map(attribute=>attribute.name),['href','xlink:href'],'embedded VML image data survives');
  assert.deepEqual(unsafeSvgImage.attributes,[],'external SVG image is removed');
  assert.deepEqual(linkedText.attributes,[],'document links remain disabled');
  assert.deepEqual(bitmap.attributes.map(attribute=>attribute.name),['src'],'embedded bitmap data survives');
  messages.length=0;
  vm.runInContext(`let resolvePage,resolveImage,resolveLayout;
    const testDocument={images:[{decode:()=>new Promise(resolve=>resolveImage=resolve)}],fonts:{ready:Promise.resolve()}};
    let resizedViewport;
    rendition={next:()=>new Promise(resolve=>resolvePage=resolve),prev:()=>Promise.resolve(),
      getContents:()=>[{document:testDocument}],resize:(width,height)=>{resizedViewport=[width,height];},display:()=>new Promise(resolve=>resolveLayout=resolve)};
    operation('101','next');`,context);
  await flush();assert.deepEqual(messages,[],'dispatch is not completion');
  vm.runInContext('resolvePage()',context);await flush();assert.deepEqual(messages,[],'wait for image decode');
  vm.runInContext('resolveImage()',context);await flush();assert.deepEqual(messages,['done:101']);
  messages.length=0;
  vm.runInContext("testDocument.images=[];operation('102','resize');operation('103','previous');",context);
  // The native resize message can precede the browser's viewport update.
  for(let i=0;i<10;i++)await Promise.resolve();
  assert.equal(vm.runInContext('resizedViewport',context),undefined,'resize does not measure the old viewport');
  context.innerWidth=1024;context.innerHeight=768;
  await flush();assert.deepEqual(messages,[],'resize waits for EPUB display');
  assert.deepEqual(Array.from(vm.runInContext('resizedViewport',context)),[1024,768],'resize uses the updated viewport');
  vm.runInContext('resolveLayout()',context);await flush();assert.deepEqual(messages,['done:102','done:103'],'operations retain identity and order');
  messages.length=0;
  vm.runInContext(`
    epubReady=true;
    rendition.settings={width:1024,height:768};
    rendition.resize=(width,height)=>{rendition.settings={width,height};resizedViewport=[width,height];};
    innerWidth=480;innerHeight=640;
    window.resize();window.resize();`,context);
  await flush();
  assert.deepEqual(Array.from(vm.runInContext('resizedViewport',context)),[480,640],'late viewport change reflows the EPUB');
  vm.runInContext('resolveLayout()',context);await flush();
  assert.deepEqual(messages,[],'viewport correction does not acknowledge another operation');
  vm.runInContext("rendition.next=()=>Promise.reject(new Error('layout failed'));operation('104','next');",context);
  await flush();assert.deepEqual(messages,['failed:104']);
  messages.length=0;
  vm.runInContext(`const root={scrollTop:0,scrollHeight:2000};
    htmlFrame={clientHeight:600,contentDocument:testDocument,contentWindow:{innerHeight:600,document:{scrollingElement:root},scrollBy:(x,y)=>root.scrollTop+=y}};
    operation('105','next');`,context);
  await flush();assert(messages.includes('done:105'),'HTML/DOCX page completion');
  assert.equal(vm.runInContext('root.scrollTop',context),576);
  messages.length=0;vm.runInContext("operation('106','resize')",context);await flush();assert(messages.includes('done:106'),'HTML/DOCX layout completion');
  vm.runInContext(`
    let position=500;
    const savedAnchor={getBoundingClientRect:()=>({top:position-root.scrollTop})};
    const displacedAnchor={getBoundingClientRect:()=>({top:24})};
    const win=htmlFrame.contentWindow;
    win.innerWidth=800;win.document.caretRangeFromPoint=()=>savedAnchor;
    root.scrollTop=476;htmlState();
    win.innerWidth=1200;win.innerHeight=900;position=300;root.scrollTop=100;
    win.document.caretRangeFromPoint=()=>displacedAnchor;htmlState();
  `,context);
  assert.equal(vm.runInContext('htmlAnchor===savedAnchor',context),true,'resize scroll retains the reading anchor');
  vm.runInContext('restoreHtml();htmlState()',context);
  assert.equal(vm.runInContext('root.scrollTop',context),276,'restore uses the original text position and offset');
  assert.equal(vm.runInContext('htmlAnchor===savedAnchor',context),true,'restoration scroll does not replace the anchor');
  vm.runInContext('root.scrollTop+=100;htmlState()',context);
  assert.equal(vm.runInContext('htmlAnchor===displacedAnchor',context),true,'ordinary scrolling updates the reading anchor');
  messages.length=0;
  vm.runInContext(`
    const cfi='epubcfi(/6/4[chapter]!/4/2/6:12)';
    report({start:{cfi,index:1,displayed:{page:4}},atStart:false,atEnd:false});
  `,context);
  const mark=messages.find(message=>message.startsWith('position:'));
  assert(mark,'EPUB relocation reports its text anchor');
  context.mark=mark;
  await vm.runInContext(`
    book={spine:{get:target=>target===cfi}};
    let restoredCfi;
    rendition.display=async target=>{restoredCfi=target;};
    chrome.webview.message({data:'resume:'+mark.slice(9)});
    resumeEpub()
  `,context);
  assert(vm.runInContext('restoredCfi===cfi&&anchorCfi===cfi',context),'restore saved CFI');
  await vm.runInContext("savedLocation='%invalid';restoredCfi=null;resumeEpub()",context);
  assert.equal(vm.runInContext('restoredCfi',context),null,'bad CFI stays at normal opening');
  messages.length=0;
  vm.runInContext(`
    const body={childNodes:[]},leaf={parentNode:body};body.childNodes.push(leaf);
    const testDoc={body,scrollingElement:root,createRange:()=>({
      setStart(node,offset){if(node!==leaf||offset!==7)throw Error('wrong anchor');},
      collapse(){},getClientRects:()=>[{}],getBoundingClientRect:()=>({top:900-root.scrollTop})
    })};
    root.clientHeight=600;root.scrollTop=500;
    htmlAnchor={startContainer:leaf,startOffset:7};htmlOffset=24;
    saveHtmlLocation(testDoc,root);
  `,context);
  context.encoded=messages[0].slice(9);
  vm.runInContext("savedLocation=encoded;root.scrollTop=0;resumeHtml(testDoc)",context);
  assert.equal(vm.runInContext('root.scrollTop',context),876,'Word and HTML restore a reflowed text anchor');
  vm.runInContext('body.childNodes=[];root.scrollTop=0;resumeHtml(testDoc)',context);
  assert.equal(vm.runInContext('root.scrollTop',context),500,'missing anchor retains scroll progress');
  vm.runInContext('root.scrollTop=1400.25;saveHtmlLocation(testDoc,root)',context);
  assert.equal(JSON.parse(decodeURIComponent(messages.at(-1).slice(9))).progress,1,'fractional scroll at the end stays valid');
  messages.length=0;
  vm.runInContext(`
    rendition.manager={container:{scrollLeft:296.89,scrollTop:0}};
    const first={atStart:true,start:{index:0,cfi,displayed:{page:1}}};
    report(first);
    rendition.manager.container.scrollLeft=0;
    report(first);
  `,context);
  assert.deepEqual(messages,['state:00','state:10'],'fractional page two still allows a backward turn');
  // A return to start updates the bookmark before completion, even if the
  // rendition reports a stale location while changing sections.
  messages.length=0;
  vm.runInContext('htmlReady=true;htmlFrame.contentDocument.scrollingElement=root;root.scrollTo=({top})=>root.scrollTop=top;chrome.webview.message({data:"op:107:start"})',context);
  await flush();
  assert.equal(vm.runInContext('root.scrollTop',context),0);
  assert.equal(JSON.parse(decodeURIComponent(messages.find(m=>m.startsWith('position:')).slice(9))).progress,0);
  assert.equal(messages.at(-1),'done:107');
  messages.length=0;
  vm.runInContext('htmlFrame=null;firstReadingIndex=1;rendition.currentLocation=()=>first;rendition.display=async target=>{restoredCfi=target;report({...first,start:{...first.start,cfi:"stale"}})};chrome.webview.message({data:"op:108:start"})',context);
  await flush();
  assert.equal(vm.runInContext('restoredCfi',context),1,'skip duplicate cover when returning to start');
  assert.equal(messages.filter(m=>m.startsWith('position:')).at(-1),mark);
  assert.equal(messages.at(-1),'done:108');
  console.log('PASS: EPUB and HTML/DOCX completion, image decode, operation queue and errors');
}
run().catch(error=>{console.error(error);process.exitCode=1;});
