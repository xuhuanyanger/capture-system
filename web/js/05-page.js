let refreshingCamera=false;
document.getElementById('camera').onload=()=>{document.getElementById('cameraState').textContent='实时预览中';};document.getElementById('camera').onerror=()=>{document.getElementById('cameraState').textContent='画面断开，请点击刷新画面';};
