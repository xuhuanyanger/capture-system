const videoPlayer=document.getElementById('playback');
const videoSeek=document.getElementById('videoSeek');
let draggingSeek=false;
function formatTime(seconds){if(!Number.isFinite(seconds)){return '--:--';}const total=Math.floor(seconds);return Math.floor(total/60).toString().padStart(2,'0')+':'+(total%60).toString().padStart(2,'0');}
function updateSeek(){const duration=videoPlayer.duration;const ready=Number.isFinite(duration)&&duration>0;videoSeek.disabled=!ready;if(!draggingSeek){videoSeek.value=ready?Math.round(videoPlayer.currentTime/duration*1000):0;}document.getElementById('videoTime').textContent=formatTime(videoPlayer.currentTime)+' / '+formatTime(duration);}
videoPlayer.addEventListener('loadedmetadata',updateSeek);videoPlayer.addEventListener('durationchange',updateSeek);videoPlayer.addEventListener('timeupdate',updateSeek);
videoSeek.addEventListener('input',()=>{draggingSeek=true;document.getElementById('videoTime').textContent=formatTime(Number(videoSeek.value)/1000*videoPlayer.duration)+' / '+formatTime(videoPlayer.duration);});
videoSeek.addEventListener('change',()=>{if(Number.isFinite(videoPlayer.duration)){videoPlayer.currentTime=Number(videoSeek.value)/1000*videoPlayer.duration;}draggingSeek=false;});
let isRecording=false;
async function syncRecording(){const r=await fetch('/api/record');const d=await r.json();isRecording=d.recording;updateRecordIcon();}
async function toggleRecording(){const b=document.getElementById('recordButton');b.disabled=true;try{const r=await fetch(isRecording?'/api/record/stop':'/api/record/start',{method:'POST'});const d=await r.json();if(!r.ok)throw Error(d.error);isRecording=d.recording;updateRecordIcon();document.getElementById('cameraState').textContent=isRecording?'正在录制':'已保存：'+d.file;if(!isRecording)await loadVideos();}catch(e){document.getElementById('cameraState').textContent=e.message}finally{b.disabled=false}}
document.getElementById('camera').hidden=false;document.getElementById('camera').src='/camera.mjpg';document.getElementById('cameraState').textContent='实时预览中';syncRecording();
