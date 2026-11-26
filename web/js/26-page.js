function formatRemainingTime(seconds){const total=Math.max(0,Math.floor(seconds));return Math.floor(total/3600)+'小时 '+Math.floor(total%3600/60)+'分钟 '+total%60+'秒';}
