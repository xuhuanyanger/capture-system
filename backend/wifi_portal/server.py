#!/usr/bin/env python3
"""Board portal backend: Wi-Fi, camera recording, playback and device status."""
import json
import subprocess
import glob
import os
import threading
import datetime
import shutil
import time
import socket
import hashlib
import mimetypes
from collections import deque
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from urllib.parse import unquote
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

CAMERA_LOCK = threading.Lock()
RECORDINGS = Path('/data/recordings').resolve()
RECORD_LOCK = threading.Lock()
RECORDER = None
RECORD_PATH = None
CAMERA_PROCESS = None
COMPAT_LOCK = threading.Lock()
COMPAT_ROOT = Path('/data/portal-playback-cache')
CPU_SAMPLE_LOCK = threading.Lock()
CPU_SAMPLE = None
FRAME_TIMES = deque(maxlen=150)
RECORD_STARTED = None
RECORD_RESULT = '暂无录像'
LAST_RECORD_DURATION = 0
LAST_RECORD_RATE = None

def read_optional(path):
    try:
        return Path(path).read_text().strip().strip('\x00')
    except OSError:
        return None

def command_output(args):
    try:
        result = subprocess.run(args, capture_output=True, text=True, timeout=3)
        return result.stdout.strip() if result.returncode == 0 else None
    except (OSError, subprocess.TimeoutExpired):
        return None

def device_details():
    now = time.monotonic()
    frames = list(FRAME_TIMES.copy())
    fps = round((len(frames)-1)/(frames[-1]-frames[0]), 1) if len(frames)>1 and now-frames[-1]<3 else 0
    active = RECORDER is not None and RECORDER.poll() is None
    duration = now-RECORD_STARTED if active and RECORD_STARTED else LAST_RECORD_DURATION
    size = RECORD_PATH.stat().st_size if RECORD_PATH and RECORD_PATH.exists() else 0
    rate = size/duration if active and duration>3 and size else LAST_RECORD_RATE
    disk = shutil.disk_usage(RECORDINGS if RECORDINGS.exists() else '/data')
    connection = command_output(['nmcli', '-g', 'GENERAL.CONNECTION,IP4.ADDRESS', 'device', 'show', 'wlan0'])
    station = command_output(['iw', 'dev', 'wlan0', 'link']) or ''
    signal_value = next((line.strip().split(':',1)[1].strip() for line in station.splitlines() if 'signal:' in line), None)
    clients = command_output(['iw', 'dev', 'wlan1', 'station', 'dump'])
    batteries = []
    for supply in Path('/sys/class/power_supply').glob('*'):
        if read_optional(supply/'type') == 'Battery':
            batteries.append({'level': read_optional(supply/'capacity'), 'status': read_optional(supply/'status')})
    alerts = []
    if not glob.glob('/dev/v4l/by-id/*video-index0'):
        alerts.append('USB 摄像头未连接')
    elif fps == 0:
        alerts.append('实时画面暂无输入，请打开或刷新预览')
    if RECORDER is not None and RECORDER.poll() is not None:
        alerts.append('录像编码器已退出，请停止录制并重试')
    if disk.free < 1024**3:
        alerts.append('录像存储空间不足 1 GB')
    if RECORD_RESULT.startswith('失败'):
        alerts.append(RECORD_RESULT)
    return {'camera': {'connected': bool(glob.glob('/dev/v4l/by-id/*video-index0')), 'resolution': '3840 × 1200', 'fps': fps},
            'recording': {'active': active, 'seconds': round(duration), 'bytes': size, 'result': RECORD_RESULT,
                          'file': RECORD_PATH.name if RECORD_PATH else None,
                          'remaining_seconds': round(disk.free/rate) if rate else None},
            'network': {'connection': connection, 'signal': signal_value, 'hotspot_clients': clients.count('Station ') if clients is not None else None},
            'device': {'name': 'omniEgo-V1', 'serial': read_optional('/proc/device-tree/serial-number'),
                       'version': 'Wi-Fi Portal 1.1', 'uptime': float(Path('/proc/uptime').read_text().split()[0])},
            'battery': batteries, 'alerts': alerts}

def board_status():
    global CPU_SAMPLE
    values = [int(value) for value in Path('/proc/stat').read_text().splitlines()[0].split()[1:9]]
    sample = (sum(values), values[3] + values[4])
    with CPU_SAMPLE_LOCK:
        previous = CPU_SAMPLE
        CPU_SAMPLE = sample
    cpu = None
    if previous and sample[0] > previous[0]:
        cpu = round(100 * (1 - (sample[1] - previous[1]) / (sample[0] - previous[0])), 1)
    memory = {}
    for line in Path('/proc/meminfo').read_text().splitlines():
        key, value = line.split(':', 1)
        memory[key] = int(value.strip().split()[0]) * 1024
    disk = shutil.disk_usage('/')
    temperatures = []
    for zone in Path('/sys/class/thermal').glob('thermal_zone*'):
        try:
            if (zone / 'type').read_text().strip() != 'soc-thermal':
                continue
            temperatures.append({'name': (zone / 'type').read_text().strip(),
                                 'celsius': round(int((zone / 'temp').read_text()) / 1000, 1)})
        except (OSError, ValueError) as error:
            print('Temperature unavailable:', zone.name, str(error), flush=True)
    return {'cpu_percent': cpu,
            'memory': {'total': memory['MemTotal'], 'used': memory['MemTotal'] - memory['MemAvailable']},
            'emmc': {'total': disk.total, 'used': disk.used, 'free': disk.free, 'mount': '/'},
            'temperatures': temperatures, 'details': device_details()}

def set_recording(start):
    global RECORDER, RECORD_PATH, RECORD_STARTED, RECORD_RESULT, LAST_RECORD_DURATION, LAST_RECORD_RATE
    with RECORD_LOCK:
        if start and RECORDER is None:
            RECORDINGS.mkdir(parents=True, exist_ok=True)
            RECORD_PATH = RECORDINGS / ('web_' + datetime.datetime.now().strftime('%Y%m%d_%H%M%S_%f') + '.mp4')
            RECORDER = subprocess.Popen(['ffmpeg', '-loglevel', 'error', '-f', 'mjpeg',
                '-r', '15', '-i', 'pipe:0', '-an', '-c:v', 'libx264', '-preset', 'ultrafast',
                '-threads', '2', '-crf', '25', '-pix_fmt', 'yuv420p', '-movflags', '+faststart', str(RECORD_PATH)], stdin=subprocess.PIPE)
            RECORD_STARTED = time.monotonic()
            RECORD_RESULT = '录制中'
        elif not start and RECORDER is not None:
            RECORDER.stdin.close()
            try:
                code = RECORDER.wait(timeout=30)
            except subprocess.TimeoutExpired:
                RECORDER.kill()
                RECORDER.wait()
                RECORDER = None
                raise ValueError('保存超时')
            RECORDER = None
            LAST_RECORD_DURATION = time.monotonic() - RECORD_STARTED
            RECORD_RESULT = '失败：录像保存失败' if code else '已保存'
            if not code and RECORD_PATH.exists() and LAST_RECORD_DURATION:
                LAST_RECORD_RATE = RECORD_PATH.stat().st_size / LAST_RECORD_DURATION
            if code:
                raise ValueError('保存失败')
        return {'recording': RECORDER is not None, 'file': RECORD_PATH.name if RECORD_PATH else ''}

def run(args):
    return subprocess.run(['nmcli', *args], capture_output=True, text=True, timeout=50)


WEB_ROOT = Path(os.environ.get("PORTAL_WEB_ROOT", str(Path(__file__).resolve().parents[2] / "web"))).resolve()

class PortalHandler(BaseHTTPRequestHandler):
    def serve_recording(self):
        root = COMPAT_ROOT if self.path.startswith('/compatible/') else RECORDINGS
        prefix = '/compatible/' if root == COMPAT_ROOT else '/recordings/'
        path = (root / unquote(self.path.split('?', 1)[0][len(prefix):])).resolve()
        if not path.is_relative_to(root) or path.suffix.lower() != '.mp4' or not path.is_file():
            return self.reply(404, {'error': '录像不存在'})
        with path.open('rb') as source:
            size = os.fstat(source.fileno()).st_size
            start, end = 0, size - 1
            requested = self.headers.get('Range')
            if requested:
                try:
                    unit, span = requested.split('=', 1)
                    first, last = span.split('-', 1)
                    if unit != 'bytes':
                        raise ValueError('unsupported range')
                    start = int(first) if first else max(0, size - int(last))
                    end = min(int(last), size - 1) if first and last else size - 1
                    if start < 0 or start > end:
                        raise ValueError('invalid range')
                except ValueError:
                    self.send_response(416)
                    self.send_header('Content-Range', f'bytes */{size}')
                    self.end_headers()
                    return
            self.send_response(206 if requested else 200)
            self.send_header('Content-Type', 'video/mp4')
            self.send_header('Accept-Ranges', 'bytes')
            self.send_header('Content-Length', str(end - start + 1))
            if requested:
                self.send_header('Content-Range', f'bytes {start}-{end}/{size}')
            self.end_headers()
            source.seek(start)
            remaining = end - start + 1
            try:
                while remaining:
                    chunk = source.read(min(65536, remaining))
                    if not chunk:
                        break
                    self.wfile.write(chunk)
                    remaining -= len(chunk)
            except (BrokenPipeError, ConnectionResetError):
                pass  # User stopped or sought playback.

    def stream_camera(self):
        global CAMERA_PROCESS
        if not CAMERA_LOCK.acquire(blocking=False):
            return self.reply(409, {'error': '摄像头正在被另一个页面预览'})
        process = None
        preview = None
        executor = None
        try:
            devices = sorted(glob.glob('/dev/v4l/by-id/*video-index0'))
            if not devices:
                return self.reply(503, {'error': '未找到 USB 摄像头'})
            process = subprocess.Popen(
                ['ffmpeg', '-hide_banner', '-loglevel', 'error', '-f', 'v4l2',
                 '-input_format', 'mjpeg', '-video_size', '3840x1200', '-framerate', '15',
                 '-i', os.path.realpath(devices[0]), '-c:v', 'copy',
                 '-f', 'mpjpeg', '-boundary_tag', 'frame', 'pipe:1'],
                stdout=subprocess.PIPE)
            CAMERA_PROCESS = process
            preview = subprocess.Popen(['ffmpeg', '-loglevel', 'error', '-f', 'mjpeg',
                '-r', '15', '-i', 'pipe:0', '-vf', 'scale=1280:400', '-c:v', 'mjpeg',
                '-threads', '2', '-q:v', '7', '-f', 'mpjpeg', '-boundary_tag', 'frame', 'pipe:1'],
                stdin=subprocess.PIPE, stdout=subprocess.PIPE)
            def feed_preview():
                try:
                    while True:
                        original = process.stdout.read1(65536)
                        if not original:
                            break
                        for _ in range(original.count(b'\xff\xd9')):
                            FRAME_TIMES.append(time.monotonic())
                        with RECORD_LOCK:
                            if RECORDER is not None:
                                try:
                                    RECORDER.stdin.write(original)
                                except BrokenPipeError:
                                    print('Recording encoder exited', flush=True)
                        preview.stdin.write(original)
                except (BrokenPipeError, ValueError) as error:
                    print('Preview input closed:', str(error), flush=True)
                finally:
                    preview.stdin.close()
            executor = ThreadPoolExecutor(max_workers=1, thread_name_prefix='preview-feed')
            executor.submit(feed_preview)
            self.connection.settimeout(8)
            self.send_response(200)
            self.send_header('Content-Type', 'multipart/x-mixed-replace; boundary=frame')
            self.send_header('Cache-Control', 'no-store')
            self.end_headers()
            while True:
                chunk = preview.stdout.read1(65536)
                if not chunk:
                    break
                self.wfile.write(chunk)
                self.wfile.flush()
        except (BrokenPipeError, ConnectionResetError, TimeoutError):
            pass  # Phone closed the preview.
        finally:
            if preview:
                if preview.poll() is None:
                    preview.terminate()
                try:
                    preview.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    preview.kill()
                    preview.wait()
            if process:
                if process.poll() is None:
                    process.terminate()
                try:
                    process.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
                process.stdout.close()
            if executor:
                executor.shutdown(wait=True)
            if preview:
                preview.stdout.close()
            CAMERA_LOCK.release()

    def reply(self, code, value, mime='application/json'):
        data = value.encode() if isinstance(value, str) else json.dumps(value, ensure_ascii=False).encode()
        self.send_response(code)
        self.send_header('Content-Type', mime + '; charset=utf-8')
        self.send_header('Content-Length', str(len(data)))
        self.send_header('Cache-Control', 'no-store')
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        request_path = self.path.split('?', 1)[0]
        if request_path == '/' or request_path.startswith('/web/'):
            relative = 'index.html' if request_path == '/' else unquote(request_path[5:])
            target = (WEB_ROOT / relative).resolve()
            if not target.is_relative_to(WEB_ROOT) or not target.is_file():
                return self.reply(404, {'error': 'Static file not found'})
            data = target.read_bytes()
            self.send_response(200)
            self.send_header('Content-Type', mimetypes.guess_type(str(target))[0] or 'application/octet-stream')
            self.send_header('Content-Length', str(len(data)))
            self.send_header('Cache-Control', 'no-store')
            self.end_headers()
            self.wfile.write(data)
            return
        if self.path == '/magine-logo.png':
            data = Path(__file__).with_name('magine-logo.png').read_bytes()
            self.send_response(200)
            self.send_header('Content-Type', 'image/png')
            self.send_header('Content-Length', str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return
        if self.path.startswith('/compatible/'):
            return self.serve_recording()
        if self.path.startswith('/api/speedtest?'):
            self.send_response(200)
            self.send_header('Content-Type', 'application/octet-stream')
            self.send_header('Content-Length', str(32 * 1024 * 1024))
            self.send_header('Cache-Control', 'no-store')
            self.end_headers()
            block = bytes(65536)
            try:
                for _ in range(512):
                    self.wfile.write(block)
            except (BrokenPipeError, ConnectionResetError):
                pass  # User cancelled the test.
            return
        if self.path == '/api/system':
            return self.reply(200, board_status())
        if self.path == '/api/record':
            return self.reply(200, {'recording': RECORDER is not None})
        if self.path == '/api/videos':
            files = sorted(RECORDINGS.rglob('*.mp4'), key=lambda p: p.stat().st_mtime, reverse=True)
            return self.reply(200, [{'path': str(p.relative_to(RECORDINGS)), 'size': p.stat().st_size}
                                    for p in files if p.resolve().is_relative_to(RECORDINGS)])
        if self.path.startswith('/recordings/'):
            return self.serve_recording()
        if self.path.split('?', 1)[0] == '/camera.mjpg':
            return self.stream_camera()
        if self.path not in ('/', '/api/scan'):
            self.send_response(302)
            self.send_header('Location', 'http://10.42.0.1/')
            self.send_header('Cache-Control', 'no-store')
            self.send_header('Content-Length', '0')
            self.end_headers()
            return
        if self.path != '/api/scan':
            return self.reply(404, {'error': 'Not found'})
        try:
            result = run(['-t', '-f', 'SSID,SIGNAL,SECURITY', 'device', 'wifi', 'list', 'ifname', 'wlan0', '--rescan', 'yes'])
            if result.returncode:
                return self.reply(503, {'error': '扫描失败，请重试'})
            networks = {}
            for line in result.stdout.splitlines():
                fields = line.rsplit(':', 2)
                if len(fields) != 3 or not fields[0]:
                    continue
                name = fields[0].replace(r'\:', ':').replace(r'\\', '\\')
                item = {'ssid': name, 'signal': int(fields[1]), 'security': fields[2] or '开放网络'}
                if name not in networks or item['signal'] > networks[name]['signal']:
                    networks[name] = item
            self.reply(200, sorted(networks.values(), key=lambda n: -n['signal']))
        except (ValueError, subprocess.TimeoutExpired):
            self.reply(503, {'error': '扫描超时或数据异常，请重试'})

    def do_POST(self):
        if self.path == '/api/compatible':
            if not COMPAT_LOCK.acquire(blocking=False):
                return self.reply(409, {'error': '另一个录像正在处理，请稍后重试'})
            try:
                length = int(self.headers.get('Content-Length', '0'))
                if not 0 < length <= 8192:
                    raise ValueError('请求无效')
                name = json.loads(self.rfile.read(length)).get('path')
                if not isinstance(name, str):
                    raise ValueError('录像路径无效')
                source = (RECORDINGS / name).resolve()
                if not source.is_relative_to(RECORDINGS) or not source.is_file() or source.suffix.lower() != '.mp4':
                    raise ValueError('录像不存在')
                if RECORDER and RECORD_PATH == source:
                    raise ValueError('请先停止录制')
                stat = source.stat()
                key = hashlib.sha256(f'{source}:{stat.st_size}:{stat.st_mtime_ns}'.encode()).hexdigest()
                COMPAT_ROOT.mkdir(parents=True, exist_ok=True)
                output = COMPAT_ROOT / (key + '.mp4')
                if not output.exists():
                    if shutil.disk_usage(COMPAT_ROOT).free < 1024**3:
                        raise ValueError('存储空间不足')
                    temporary = COMPAT_ROOT / (key + '.pending.mp4')
                    result = subprocess.run(['ffmpeg', '-y', '-loglevel', 'error', '-i', str(source),
                        '-map', '0:v:0', '-an', '-vf', 'scale=1280:-2,fps=15',
                        '-c:v', 'libx264', '-threads', '2', '-preset', 'ultrafast',
                        '-profile:v', 'baseline', '-level:v', '3.1', '-pix_fmt', 'yuv420p',
                        '-crf', '25', '-movflags', '+faststart', str(temporary)],
                        stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, timeout=600)
                    if result.returncode:
                        raise ValueError('兼容版本生成失败')
                    temporary.replace(output)
                return self.reply(200, {'url': '/compatible/' + output.name})
            except (ValueError, OSError, subprocess.TimeoutExpired) as error:
                return self.reply(400, {'error': str(error)})
            finally:
                COMPAT_LOCK.release()
        if self.path == '/api/videos/delete':
            try:
                length = int(self.headers.get('Content-Length', '0'))
                if not 0 < length <= 262144:
                    raise ValueError('请求无效')
                paths = json.loads(self.rfile.read(length)).get('paths')
                if not isinstance(paths, list) or not paths or len(paths) > 1000:
                    raise ValueError('请选择录像（最多 1000 个）')
                targets = []
                for name in paths:
                    if not isinstance(name, str):
                        raise ValueError('录像路径无效')
                    target = (RECORDINGS / name).resolve()
                    if not target.is_relative_to(RECORDINGS) or target.suffix.lower() != '.mp4' or not target.is_file():
                        raise ValueError('录像不存在或路径无效')
                    if RECORDER is not None and RECORD_PATH and target == RECORD_PATH.resolve():
                        raise ValueError('不能删除正在录制的文件')
                    targets.append(target)
                for target in set(targets):
                    target.unlink()
                return self.reply(200, {'deleted': len(set(targets))})
            except (ValueError, OSError, AttributeError) as error:
                return self.reply(400, {'error': str(error)})
        if self.path == '/api/camera/refresh':
            process = CAMERA_PROCESS
            if process and process.poll() is None:
                process.terminate()
            # Wait for the previous HTTP stream's finally block to close the
            # camera and release ownership before the phone reconnects.
            if not CAMERA_LOCK.acquire(timeout=12):
                return self.reply(503, {'error': 'camera release timed out'})
            CAMERA_LOCK.release()
            return self.reply(200, {'message': 'refreshing'})
        if self.path in ('/api/record/start', '/api/record/stop'):
            try:
                return self.reply(200, set_recording(self.path.endswith('/start')))
            except ValueError as error:
                return self.reply(500, {'error': str(error)})
        if self.path != '/api/connect':
            return self.reply(404, {'error': 'Not found'})
        try:
            length = int(self.headers.get('Content-Length', 0))
            if not 0 < length <= 1024:
                return self.reply(400, {'error': '请求无效'})
            data = json.loads(self.rfile.read(length))
            ssid, password = data.get('ssid'), data.get('password', '')
            if not isinstance(ssid, str) or not ssid or not isinstance(password, str):
                return self.reply(400, {'error': '请输入 Wi-Fi 名称'})
            args = ['--wait', '40', 'device', 'wifi', 'connect', ssid, 'ifname', 'wlan0']
            if password:
                args += ['password', password]
            result = run(args)
            if result.returncode:
                return self.reply(400, {'error': '连接失败，请检查密码和信号后重试'})
            address = run(['-g', 'IP4.ADDRESS', 'device', 'show', 'wlan0']).stdout.strip()
            self.reply(200, {'message': '连接成功，板卡地址：' + address})
        except (ValueError, AttributeError, subprocess.TimeoutExpired):
            self.reply(400, {'error': '请求无效或连接超时'})

if __name__ == '__main__':
    ThreadingHTTPServer(('10.42.0.1', 80), PortalHandler).serve_forever()
