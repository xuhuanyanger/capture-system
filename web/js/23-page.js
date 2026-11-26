function exitPortalFullscreen(){document.querySelectorAll('.expanded').forEach(panel=>{panel.classList.remove('expanded');});document.body.classList.remove('portalFullscreen');document.body.style.overflow='';}
function togglePortalFullscreen(panel){const wasExpanded=panel.classList.contains('expanded');exitPortalFullscreen();if(!wasExpanded){panel.classList.add('expanded');document.body.classList.add('portalFullscreen');}}
fullscreenVideo=function(){togglePortalFullscreen(document.getElementById('videoPanel'));};
fullscreenLive=function(){togglePortalFullscreen(document.getElementById('livePanel'));};
document.addEventListener('keydown',event=>{if(event.key==='Escape'){exitPortalFullscreen();}});
window.addEventListener('hashchange',exitPortalFullscreen);
