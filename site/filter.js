const search = document.querySelector('input')
const groups = [...document.querySelectorAll('.group')]
const links = [...document.querySelectorAll('aside a')]
const normalize = text => text.toLowerCase().replaceAll('ё','е')
function highlight(){
  const current = groups.filter(g=>!g.hidden && g.getBoundingClientRect().top<=130).at(-1)
  links.forEach((link,i)=>link.classList.toggle('active',groups[i]===current))
}
function filter(){
  const query = normalize(search.value).trim().replace(/^\./,'')
  groups.forEach((group,i)=>{
    const all = normalize(group.querySelector('h3').textContent).includes(query)
    for(const entry of group.querySelectorAll('article')){
      entry.hidden = !all && !normalize(entry.textContent).includes(query)
    }
    links[i].hidden = group.hidden = !group.querySelector('article:not([hidden])')
  })
  document.querySelector('[role=status]').hidden = groups.some(g=>!g.hidden)
  highlight()
}
search.hidden=false
search.addEventListener('input',filter)
window.addEventListener('pageshow',filter)
window.addEventListener('scroll',highlight,{passive:true})
document.querySelectorAll('nav a').forEach(link=>link.addEventListener('click',()=>{
  const current=[...groups,document.querySelector("#credits")].find(g=>g.getBoundingClientRect().bottom>102 && g.getBoundingClientRect().top<innerHeight/2)
  link.hash=current?.id || (document.querySelector('#formats').getBoundingClientRect().top<innerHeight/2?'formats':'top')
}))
