function controlIcon(button,path,label){button.innerHTML='<svg viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">'+path+'</svg>';button.title=label;button.setAttribute('aria-label',label);}
const playSymbol='<path d="M8 5l11 7-11 7z" fill="currentColor" stroke="none"/>';
const pauseSymbol='<path d="M8 5v14M16 5v14" stroke-width="4"/>';
const fullSymbol='<path d="M8 3H3v5m13-5h5v5M3 16v5h5m13-5v5h-5"/>';
const refreshSymbol='<path d="M20 7v5h-5M20 12a8 8 0 1 0-2 6"/>';
const startSymbol='<circle cx="12" cy="12" r="7" fill="currentColor" stroke="none"/>';
const stopSymbol='<rect x="5" y="5" width="14" height="14" rx="2" fill="currentColor" stroke="none"/>';
const playKey=document.getElementById('playToggle');function updatePlayIcon(){controlIcon(playKey,videoPlayer.paused?playSymbol:pauseSymbol,videoPlayer.paused?'播放':'暂停');}videoPlayer.addEventListener('play',updatePlayIcon);videoPlayer.addEventListener('pause',updatePlayIcon);updatePlayIcon();
document.querySelectorAll('button').forEach(button=>{const action=button.getAttribute('onclick')||'';if(action==='fullscreenVideo()'||action==='fullscreenLive()'){controlIcon(button,fullSymbol,'全屏 / 退出');}if(action==='refreshCamera()'){controlIcon(button,refreshSymbol,'刷新画面');}});
function updateRecordIcon(){controlIcon(document.getElementById('recordButton'),isRecording?stopSymbol:startSymbol,isRecording?'停止录制':'开始录制');}updateRecordIcon();setInterval(updateRecordIcon,1000);
