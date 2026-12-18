import {generate, presets} from './lib/colors.ts';
import {concreteConcepts} from './lib/concept-library.ts';
import {theoryCatalog, type TheorySettings} from './lib/theory-settings.ts';

const themes=[...presets.map(p=>p.prompt),...concreteConcepts.filter(c=>c.category==='object'||c.category==='scene').map(c=>c.label)];
const moods=['차분한','신비로운','따뜻한','차가운','몽환적인','부드러운','선명한','은은한'];
// Translate only display metadata; keep the original generation prompts and RNG sequence.
const moodLabels=['Calm','Mysterious','Warm','Cool','Dreamlike','Soft','Vivid','Subtle'];
const themeLabels=['night sea with a gentle glow','purple space and starlight','intense red flames',
  'fresh green forest','soft pink dreams','cool neutral metal','colorful triadic festival','tetradic gemstones',
  'glass and crystal','wood and timber','steel and metal','ceramics','paper and books','clocks and gears',
  'candles and lanterns','ice and snow','flowers and petals','stone and marble','gems and minerals',
  'plush toys and cotton','soap bubbles','coffee and cocoa','sea and waves','rainy scenery','sunset and twilight','space and stars'];
const ruleLabels=['Color-wheel harmony','Lightness contrast','Chroma contrast','Warm-cool contrast',
  'Area balance','Adjacent-color contrast','Color continuity','Background contrast','Hue harmony',
  'Lightness and chroma similarity','Chroma harmony','Similarity grouping','Figure-ground contrast','Adjacent-color mixing'];
export function randomSkin(seed:number) {
  let state=(seed>>>0)||0x9e3779b9;
  const next=()=>{state^=state<<13;state^=state>>>17;state^=state<<5;return state>>>0;};
  const moodIndex=next()%moods.length,themeIndex=next()%themes.length;
  const topic=moods[moodIndex]+' '+themes[themeIndex];
  const mask=next()&((1<<theoryCatalog.length)-1);
  const rules=Object.fromEntries(theoryCatalog.map((t,i)=>[t.id,!!(mask&(1<<i))])) as TheorySettings;
  const variation=next()%0x7fffffff;
  const skin=generate(topic,15,variation,16,{},rules);
  return {code:skin.sequence.map(c=>c.key).join(''),topic:moodLabels[moodIndex]+' '+themeLabels[themeIndex],mask,
    theories:ruleLabels.filter((t,i)=>mask&(1<<i)).join('\n'),variation};
}
(globalThis as any).nativeRandomSkin=randomSkin;
