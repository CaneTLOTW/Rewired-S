// Run against a standalone browser bundle of views/registers.ts, in jsdom.
const {JSDOM}=require("jsdom");
const assert=require("node:assert/strict");
const w=new JSDOM("<main></main>",{url:"http://localhost/"}).window;
for(const k of ["window","document","HTMLElement","HTMLInputElement","HTMLDetailsElement","HTMLSelectElement"])global[k]=w[k];
w.HTMLElement.prototype.scrollIntoView=()=>{};
w.HTMLDialogElement.prototype.showModal=function(){this.open=true;};
w.HTMLDialogElement.prototype.close=function(){this.open=false;};
const {RegisterView}=require("./view.cjs");
const main=document.querySelector("main");
const tick=()=>new Promise(r=>setTimeout(r,10));
let state={profile:{version:1,registers:[]},version:0,generation:14,values:[],rollback:false};
const row={id:"std_200_8221",unit:200,fc:4,address:10743,symbol:"%",type:"u16",name:"BMS",scale:0.1};
let writes=0;
global.fetch=async (url,opt={})=>{
 let result=state;
 if(url.includes("catalog="))result={registers:[row]};
 if(url.includes("history="))result={versions:[{version:1,count:0,active:false}]};
 if(url.includes("?version="))result={profile:{version:1,registers:[]}};
 if(url.includes("/api/confirm"))result={token:"abc"};
 if(url.includes("?confirm=")){
   const body=JSON.parse(opt.body);assert.equal(body.generation,state.generation);
   state={...state,profile:body.profile,generation:state.generation+1,version:2,values:[15.5]};
   writes++;result={ok:true};
 }
 return {ok:true,json:async()=>structuredClone(result)};
};
const btn=label=>{let b=Array.from(main.querySelectorAll("button")).find(x=>x.textContent.startsWith(label));assert(b,label);return b;};
const click=async label=>{btn(label).click();await tick();};
(async()=>{
 const view=new RegisterView();view.render(main);await tick();
 await click("Standards auswählen");await click("Standard bearbeiten");
 const input=main.querySelector("textarea");
 assert.equal(JSON.parse(input.value).registers[0].id,row.id);
 const edit=text=>{input.value=text;input.dispatchEvent(new w.Event("input"));};
 await click("Duplizieren");await click("Duplizieren");
 const copies=JSON.parse(input.value).registers;
 assert.equal(new Set(copies.map(r=>r.id)).size,3);
 assert(!btn("Profil speichern").disabled);
 edit("{");assert(btn("Profil speichern").disabled);
 edit(JSON.stringify({version:1,registers:[{...row,offset:2}]}));
 assert(!btn("Profil speichern").disabled);
 await click("Profil speichern");assert.equal(writes,0);
 document.querySelector("dialog .primary").click();await tick();assert.equal(writes,1);assert.equal(state.profile.registers[0].offset,2);
 await click("Versionen anzeigen");await click("V1");await click("Als Entwurf laden");
 assert.equal(JSON.parse(input.value).registers.length,0);assert.equal(writes,1);
 view.destroy();w.close();console.log("register UI smoke OK");
})().catch(err=>{console.error(err);process.exit(1)});
