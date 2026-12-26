// Read-only aggregation of the explicitly requested GUI measurement run.
// Call analyze(runDirectory) from Node; writes result files only inside that run.
import * as fs from 'node:fs/promises';

const median = a => { const b = a.filter(Number.isFinite).sort((x,y)=>x-y); return b.length ? (b[Math.floor((b.length-1)/2)]+b[Math.floor(b.length/2)])/2 : null; };
const jsonl = async p => (await fs.readFile(p,'utf8')).trim().split(/\r?\n/).filter(Boolean).map(JSON.parse);
const csv = rows => {
  if (!rows.length) return '';
  const keys = [...new Set(rows.flatMap(Object.keys))];
  const quote = x => '"'+String(x??'').replaceAll('"','""')+'"';
  return keys.map(quote).join(',')+'\n'+rows.map(r=>keys.map(k=>quote(r[k])).join(',')).join('\n')+'\n';
};

export async function analyze(run) {
  const actions = await jsonl(run+'/actions.jsonl');
  const pools = {};
  const sampleInfo = [];
  for (const name of (await fs.readdir(run)).filter(n=>/^samples-.*\.csv$/.test(n))) {
    const lines=(await fs.readFile(run+'/'+name,'utf8')).trim().split(/\r?\n/);
    const keys=lines.shift().split(',');
    const data=lines.map(line=>Object.fromEntries(line.split(',').map((v,i)=>[keys[i],i===0?v:Number(v)])));
    data.forEach(d=>{d.ms=Date.parse(d.utc);d.file=name;});
    const v=name.includes('v0310')?'0.31.0':'0.31.1';
    (pools[v]??=[]).push(data);
    const gaps=data.slice(1).map((d,i)=>d.ms-data[i].ms);
    sampleInfo.push({file:name,rows:data.length,interval_median_ms:median(gaps),interval_max_ms:Math.max(...gaps),first:data[0].utc,last:data.at(-1).utc});
  }
  function interval(version,start,end) {
    for(const pool of pools[version]) {
      if(pool[0].ms>start||pool.at(-1).ms<end)continue;
      const left=pool.findLastIndex(d=>d.ms<=start),right=pool.findIndex(d=>d.ms>=end);
      if(left<0||right<0||start-pool[left].ms>500||pool[right].ms-end>500)continue;
      const block=pool.slice(left,right+1);
      const cpu=pool[right].cpu_total_seconds-pool[left].cpu_total_seconds;
      const sec=(pool[right].ms-pool[left].ms)/1000;
      return {cpu,seconds:sec,normalized_pct:cpu/sec/24*100,ws_mib:Math.max(...block.map(d=>d.ws_bytes))/1048576,private_mib:Math.max(...block.map(d=>d.private_bytes))/1048576,ws_median_mib:median(block.map(d=>d.ws_bytes))/1048576,private_median_mib:median(block.map(d=>d.private_bytes))/1048576,file:pool[0].file};
    }
    return null;
  }
  const canonical=new Set([126,127,128,129,130,131,68,69,70,71,72,73]);
  const excluded=new Set([20,22,23,102,118]);
  const rows=[];
  for(const a of actions) {
    if(!/^G\d/.test(a.case_id)||a.repeat===0||excluded.has(a.sequence))continue;
    if(/^G04/.test(a.case_id)&&!canonical.has(a.sequence))continue;
    if(a.case_id==='G03-return')continue;
    let end=Date.parse(a.observed_utc),obs=a.observation_upper_ms;
    let note='Final screenshot reviewed; observation includes capture overhead.';
    if(a.sequence===160) {
      const p=(await jsonl(run+'/polls.jsonl')).find(p=>p.sequence===160).samples.find(p=>p.text.includes('カテゴリ表示完了'));
      end=Date.parse(p.utc);obs=end-Date.parse(a.input_start_utc);
      note='Corrected to first category-ready poll; screenshot confirms final state later. Raw 90s is harness timeout.';
    }
    const start=Date.parse(a.input_start_utc),one=interval(a.version,start,start+1000),full=interval(a.version,start,end);
    rows.push({sequence:a.sequence,case_id:a.case_id,version:a.version,repeat:a.repeat,input_start_utc:a.input_start_utc,observation_upper_ms:obs,input_call_ms:a.input_call_ms,cpu_1s_bracket_seconds:one?.seconds,cpu_1s_seconds:one?.cpu,cpu_1s_normalized_pct:one?.normalized_pct,cpu_observation_seconds:full?.cpu,cpu_observation_normalized_pct:full?.normalized_pct,ws_observation_peak_mib:full?.ws_mib,private_observation_peak_mib:full?.private_mib,sample_file:full?.file,evidence:a.evidence,note});
  }
  const summaries=[];
  for(const key of [...new Set(rows.map(r=>r.case_id+'|'+r.version))]) {
    const [id,v]=key.split('|'),b=rows.filter(r=>r.case_id===id&&r.version===v);
    const max=k=>Math.max(...b.map(r=>r[k]).filter(Number.isFinite));
    summaries.push({case_id:id,version:v,n:b.length,n_cpu_1s:b.filter(r=>Number.isFinite(r.cpu_1s_seconds)).length,n_cpu_observation:b.filter(r=>Number.isFinite(r.cpu_observation_seconds)).length,observation_median_ms:median(b.map(r=>r.observation_upper_ms)),observation_min_ms:Math.min(...b.map(r=>r.observation_upper_ms)),observation_max_ms:max('observation_upper_ms'),cpu_1s_median_seconds:median(b.map(r=>r.cpu_1s_seconds)),cpu_observation_median_seconds:median(b.map(r=>r.cpu_observation_seconds)),ws_peak_mib:max('ws_observation_peak_mib'),private_peak_mib:max('private_observation_peak_mib'),sequences:b.map(r=>r.sequence).join('/')});
  }
  const comparisons=[];
  for(const id of [...new Set(summaries.map(s=>s.case_id))]) {
    const a=summaries.find(s=>s.case_id===id&&s.version==='0.31.0'),b=summaries.find(s=>s.case_id===id&&s.version==='0.31.1');
    if(!a||!b)continue;
    comparisons.push({case_id:id,n_old:a.n,n_new:b.n,old_observation_ms:a.observation_median_ms,new_observation_ms:b.observation_median_ms,observation_delta_ms:b.observation_median_ms-a.observation_median_ms,old_cpu_1s:a.cpu_1s_median_seconds,new_cpu_1s:b.cpu_1s_median_seconds,cpu_1s_delta:b.cpu_1s_median_seconds-a.cpu_1s_median_seconds,old_cpu_observation:a.cpu_observation_median_seconds,new_cpu_observation:b.cpu_observation_median_seconds,old_ws:a.ws_peak_mib,new_ws:b.ws_peak_mib,old_private:a.private_peak_mib,new_private:b.private_peak_mib});
  }
  const idleEvents=await jsonl(run+'/idle.jsonl'),idle=[];
  for(const version of ['0.31.0','0.31.1']) {
    const begin=idleEvents.find(e=>e.version===version&&e.event==='begin'),end=idleEvents.find(e=>e.version===version&&e.event==='end');
    idle.push({version,begin:begin.utc,end:end.utc,...interval(version,Date.parse(begin.utc),Date.parse(end.utc))});
  }
  const output={rows,summaries,comparisons,idle,sampleInfo};
  for(const [name,data] of Object.entries({results:rows,summary:summaries,comparison:comparisons,idle_results:idle,sample_info:sampleInfo}))await fs.writeFile(run+'/'+name+'.csv',csv(data));
  await fs.writeFile(run+'/analysis.json',JSON.stringify(output,null,2)+'\n');
  return output;
}
