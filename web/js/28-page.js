const liveStatusOutside=document.createElement('div');liveStatusOutside.id='liveStatusOutside';document.getElementById('livePanel').after(liveStatusOutside);liveStatusOutside.append(document.getElementById('cameraState'));
function updateOutsideStatus(){liveStatusOutside.hidden=location.hash!=='#live'||document.getElementById('livePanel').classList.contains('expanded');}
window.addEventListener('hashchange',updateOutsideStatus);new MutationObserver(updateOutsideStatus).observe(document.getElementById('livePanel'),{attributes:true,attributeFilter:['class']});updateOutsideStatus();
