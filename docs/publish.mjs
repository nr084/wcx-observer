import {renderCredits} from './credits.mjs'
import {readFileSync, writeFileSync} from 'node:fs'
import {fileURLToPath} from 'node:url'
process.chdir(fileURLToPath(new URL('../',import.meta.url)))
const groups=[]
for(const line of readFileSync('docs/formats.txt','utf8').trim().split(/\r?\n/)){
  const [id,en,ru,...extra]=line.split('|')
  if(!id||!en||!ru||extra.length) throw Error(line)
  if(id.startsWith('#')) groups.push({id:id.slice(1),title:[en,ru],items:[]})
  else groups.at(-1).items.push({id,text:[en,ru]})
}
const repo='https://github.com/nr084/wcx-observer', home='https://nr084.github.io/wcx-observer/'
const version='2.2', zip=repo+'/releases/latest/download/wcx_Observer_'+version+'.zip'
const xpZip=zip.replace('.zip','_winxp.zip')
const esc=s=>s.replaceAll('&','&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;')
const credit='© '+new Date().getFullYear()+' nr084'
for(const lang of [0,1]){
  const t=(a,b)=>lang?b:a
  const root=t('./','../'), locale=t('en','ru')
  const download=t('Download ZIP','Скачать ZIP')
  const xpTitle=t('Download ZIP for Windows XP SP3 (x86 and x64)','Скачать ZIP для Windows XP SP3 (x86 и x64)')
  const xpNote=t('The archive contains x86 and x64 modules. The x86 module requires SSE2. Tested on modern Windows only.','Архив содержит модули x86 и x64. Для x86 нужен SSE2. Проверено только на современной Windows.')
  const lead=t('Browse installers, disk images and archives in Total Commander. Extract individual files without running setup or mounting a drive.','Открывайте установщики, образы дисков и архивы в Total Commander. Извлекайте отдельные файлы без запуска установки и монтирования диска.')
  const title=t('Format reference','Справочник форматов')
  const install=t('Open the ZIP in Total Commander and confirm installation. Keep the suggested extension Observer. Existing archive associations stay in place.','Откройте ZIP в Total Commander и подтвердите установку. Сохраните предложенное расширение Observer. Привязки других архиваторов останутся на месте.')
  const keys=[['Ctrl+PgDn',t('Open by content','Открыть по содержимому')],['F3',t('View a file','Просмотреть файл')],['F5',t('Extract selection','Извлечь выделенное')],['Alt+F7',t('Search inside archives','Поиск в архивах')]]
  const note=t('Select an EXE and use Ctrl+PgDn. Pressing Enter can run the installer. For Alt+F7, enable searching in archives.','На EXE нажимайте Ctrl+PgDn. Клавиша Enter может запустить установщик. Для Alt+F7 включите поиск в архивах.')
  const meta=t('Read-only plugin','Плагин только для чтения')
  const heading=(s,c)=>s+'\n'+c.repeat(s.length+3)+'\n\n'
  const link=(s,url)=>'`'+s+' <'+url+'>`_'
  const ack=renderCredits(lang,heading,link,esc)
  const alt=t(link('Русский',repo+'/blob/main/docs/RU.rst'),link('English',repo))
  let rst=heading('WCX-Observer '+version,'=')+alt+'  ·  '+link(t('Website','Сайт'),home+t('','ru/'))+'  ·  '+link(download+' (Windows x86 / x64)',zip)+'  ·  '+link(ack.title,t('#acknowledgements','#благодарности'))+'_'+'\n\n'
  rst+=link(xpTitle,xpZip)+' — '+xpNote+'\n\n'
  rst+=meta+' · Total Commander\n\n'+lead+'\n\n'+install+'\n\n'+keys.map(([k,v])=>'- **'+k+'** — '+v).join('\n')+'\n\n'+note+'\n\n'
  rst+=heading(title,'-')+groups.map(g=>link(g.title[lang],home+t('','ru/')+'#'+g.id)).join('  ·  ')+'\n\n'
  for(const g of groups){
    rst+=heading(g.title[lang],'-')
    for(const entry of g.items) rst+='**'+entry.id+'**\n\n'+entry.text[lang].replaceAll('*','\\*')+'\n\n'
  }
  writeFileSync(t('.github/README.rst','docs/RU.rst'),rst+ack.rst+credit+' · '+link('GPL-2.0-or-later',repo+'/blob/main/NOTICE.txt')+'\n')
  const number=i=>String(i+1).padStart(2,'0')
  const html=`<!doctype html>
<html lang="${locale}">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>WCX-Observer — ${t('Read-only plugin for Total Commander','Просмотр файлов в Total Commander')}</title>
<meta name="description" content="${lead}">
<link rel="alternate" hreflang="en" href="${home}">
<link rel="alternate" hreflang="ru" href="${home}ru/">
<link rel="icon" type="image/png" sizes="32x32" href="${root}favicon-32.png?v=2">
<link rel="icon" type="image/png" sizes="16x16" href="${root}favicon-16.png?v=2">
<link rel="stylesheet" href="${root}style.css">
<script defer src="${root}filter.js"></script>
</head>
<body id="top">
<header><a class="brand" href="#top"><img src="${root}observer-mark-40.png?v=2" sizes="(max-width: 530px) 32px, 40px" srcset="${[32,40,64,80,96,120].map(n=>root+"observer-mark-"+n+".png?v=2 "+n+"w").join(", ")}" width="40" height="40" alt="">WCX-Observer</a>
<nav aria-label="${t('Language','Язык')}"><a lang="en" ${lang?'':'aria-current="page"'} href="${root}index.html">English</a><a lang="ru" ${lang?'aria-current="page"':''} href="${root}ru/index.html">Русский</a></nav>
<a class="github" href="${repo}">GitHub ↗</a></header>
<main>
<section class="hero">
<div><small>Total Commander &nbsp; / &nbsp; ${meta}</small>
<h1>WCX-Observer</h1>
<p>${lead}</p>
<div class="actions"><a class="button" href="${zip}"><span>↓</span> ${download}</a><a href="#formats">${title} ↓</a></div>
<div class="spec">v${version} &nbsp; · &nbsp; Windows x86 / x64 &nbsp; · &nbsp; ${t('1.6 MiB','1,6 МиБ')}</div>
<div class="xp"><a href="${xpZip}">${xpTitle} ↓</a><span>${xpNote}</span></div></div>
<img src="${root}observer.svg?v=5" width="450" height="420" alt="">
</section>
<section class="start"><div><h2>${t('Getting started','Как пользоваться')}</h2><p>${install}</p><p>${note}</p></div>
<dl>${keys.map(([k,v])=>`<div><dt><kbd>${k}</kbd></dt><dd>${v}</dd></div>`).join('')}</dl></section>
<section id="formats">
<div class="tools"><h2>${title}</h2><input hidden type="search" aria-label="${t('Search formats','Поиск форматов')}" placeholder="${t('Search','Поиск')} — ISO, CAB, LZMA…"></div>
<div class="catalog"><aside>${groups.map((g,i)=>`<a href="#${g.id}"><b>${number(i)}</b>${esc(g.title[lang])}</a>`).join('')}<a href="#credits">${ack.title} ↓</a></aside>
<div><p role="status" hidden>${t('No matching entries. Try a file extension.','Совпадений нет. Попробуйте указать расширение файла.')}</p>
${groups.map((g,i)=>`<section class="group" id="${g.id}"><h3><b>${number(i)}</b>${esc(g.title[lang])}</h3>
${g.items.map(entry=>`<article><h4>${esc(entry.id)}</h4><p>${esc(entry.text[lang])}</p></article>`).join('\n')}</section>`).join('\n')}
</div></div></section>
${ack.html}
</main><footer><a href="#credits">${ack.title}</a><a href="${repo}">GitHub ↗</a><span>${credit}</span><a href="${repo}/blob/main/NOTICE.txt">GPL-2.0-or-later</a><a href="#top">${t('Back to top','Наверх')} ↑</a></footer>
</body></html>`
  writeFileSync(t('site/index.html','site/ru/index.html'),html+'\n')
}
