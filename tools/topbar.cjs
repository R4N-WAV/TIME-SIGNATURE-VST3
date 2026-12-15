// Bake the kit's official fixed-width bar states. Keep the preset name live.
const {chromium} = require('playwright');
const fs=require('fs'),path=require('path');
(async()=>{
 const browser=await chromium.launch({executablePath:process.env.CHROME||'/usr/bin/chromium'});
 try{
 const page=await browser.newPage({viewport:{width:960,height:40}});
 await page.route('**/*.woff2',route=>{
   let font=route.request().url().includes('Archivo')?'ArchivoNarrow-SemiBold':'IBMPlexMono-Medium';
   return route.fulfill({path:'../4-UI-KIT/juce/four_ui/fonts/'+font+'.ttf',contentType:'font/ttf'});
 });
 const src='http://127.0.0.1:41237/reference/top_bar/index.html';
 await page.route('http://127.0.0.1:41237/**',route=>{
   const file=new URL(route.request().url()).pathname;
   if(file.endsWith('.woff2'))return route.fallback();
   if(!['/reference/top_bar/index.html','/reference/top_bar/layout.js','/assets/brand/4_black.png','/generated/top_bar_tokens.js'].includes(file))return route.abort();
   return route.fulfill({path:'../4-UI-KIT'+file});
 });
 for(let i=0;i<8;++i){
   const params=new URLSearchParams({w:'960',ink:'dark',h:'40',plateBase:'#c8c2b7',name:'RINGO',preset:' ',on:((i&1)?'b':'a')+((i&2)?',bypass':''),disabled:(i&4)?'none':'paste'});
   await page.goto(src+'?'+params);
   await page.waitForSelector('[data-ready="1"]');
   const data=await page.evaluate(()=>[...document.querySelectorAll('#bar>[data-id]')].map(el=>[el.dataset.id,el.offsetLeft,el.offsetWidth]));
   if(i===0){
     console.log(data);
     const bounds=data.filter(d=>!['mark','name','separator','spacer'].includes(d[0]));
     if(bounds.length!==12 || await page.getAttribute('body','data-fits')!=='1')throw Error('bar layout mismatch');
     fs.writeFileSync('../work/BarLayout.h','constexpr int toolbar[][2]={'+bounds.map(([id,x,w])=>'{'+x+','+(x+w)+'}').join(',')+'};\n');
   }
   await page.screenshot({path:'../work/bar'+i+'.png'});
 }
 }finally{await browser.close();}
})();
