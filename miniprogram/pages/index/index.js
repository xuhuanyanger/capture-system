const SERVICE_UUID = '7c49c9f0-b3aa-4c75-9d4f-2a90d13d1000'
const CREDENTIALS_UUID = '7c49c9f1-b3aa-4c75-9d4f-2a90d13d1000'
const STATUS_UUID = '7c49c9f2-b3aa-4c75-9d4f-2a90d13d1000'
const WIFI_SCAN_UUID = '7c49c9f3-b3aa-4c75-9d4f-2a90d13d1000'
const DEVICE_NAMES = ['TS-WiFi', 'Taishan-WiFi-Setup']

function utf8Buffer(text) {
  const bytes = unescape(encodeURIComponent(text)).split('').map(c => c.charCodeAt(0))
  return new Uint8Array(bytes).buffer
}

function decodeBuffer(buffer) {
  const bytes = new Uint8Array(buffer)
  let text = ''
  for (let i = 0; i < bytes.length; i++) text += String.fromCharCode(bytes[i])
  try { return decodeURIComponent(escape(text)) } catch (_) { return text }
}

function appendBytes(first, second) {
  const joined = new Uint8Array(first.length + second.length)
  joined.set(first); joined.set(second, first.length)
  return joined
}

Page({
  data: {
    scanning: false, connected: false, provisioning: false,
    deviceId: '', deviceName: '未连接', connectionText: '点击扫描并连接',
    ssid: '', password: '', status: '等待连接设备', scanningWiFi: false, networks: []
  },

  onUnload() {
    if (this.data.deviceId) wx.closeBLEConnection({ deviceId: this.data.deviceId })
    wx.closeBluetoothAdapter()
  },

  onSSID(e) { this.setData({ ssid: e.detail.value }) },
  onPassword(e) { this.setData({ password: e.detail.value }) },
  selectNetwork(e) { this.setData({ ssid: e.currentTarget.dataset.ssid }) },

  scan() {
    this.setData({ scanning: true, status: '正在打开蓝牙…' })
    wx.openBluetoothAdapter({
      success: () => {
        wx.onBluetoothDeviceFound(result => {
          const found = result.devices.find(d => {
            const name = d.name || d.localName || ''
            const services = (d.advertisServiceUUIDs || []).map(uuid => uuid.toLowerCase())
            return DEVICE_NAMES.includes(name) || services.includes(SERVICE_UUID)
          })
          if (found) this.connect(found)
        })
        wx.startBluetoothDevicesDiscovery({
          // Do not ask WeChat to filter by service UUID at controller level.
          // Some Android/iOS implementations only expose UUIDs in scan
          // responses; filter by our short local name in JavaScript instead.
          allowDuplicatesKey: false,
          success: () => this.setData({ status: '正在搜索泰山派…' }),
          fail: err => this.fail('无法开始扫描蓝牙设备', err)
        })
      },
      fail: err => this.fail('请打开手机蓝牙并允许附近设备权限', err)
    })
  },

  connect(device) {
    wx.stopBluetoothDevicesDiscovery()
    this.setData({ status: '正在连接…', deviceName: device.name || device.localName || DEVICE_NAMES[0] })
    wx.createBLEConnection({
      deviceId: device.deviceId,
      timeout: 15000,
      success: () => {
        this.setData({ deviceId: device.deviceId, connected: true, scanning: false, connectionText: '已连接', status: '正在发现配网服务…' })
        wx.setBLEMTU({ deviceId: device.deviceId, mtu: 247, fail: () => {} })
        this.discover()
      },
      fail: err => this.fail('连接失败，请靠近板卡后重试', err)
    })
  },

  discover() {
    wx.getBLEDeviceServices({
      deviceId: this.data.deviceId,
      success: res => {
        const service = res.services.find(s => s.uuid.toLowerCase() === SERVICE_UUID)
        if (!service) return this.fail('未发现泰山派配网服务')
        wx.getBLEDeviceCharacteristics({
          deviceId: this.data.deviceId, serviceId: service.uuid,
          success: res => {
            const status = res.characteristics.find(c => c.uuid.toLowerCase() === STATUS_UUID)
            const credentials = res.characteristics.find(c => c.uuid.toLowerCase() === CREDENTIALS_UUID)
            const wifiScan = res.characteristics.find(c => c.uuid.toLowerCase() === WIFI_SCAN_UUID)
            if (!status || !credentials || !wifiScan) return this.fail('配网特征不完整，请更新板卡服务')
            this.serviceId = service.uuid; this.statusId = status.uuid; this.credentialsId = credentials.uuid; this.wifiScanId = wifiScan.uuid
            this.scanBytes = new Uint8Array(0)
            wx.onBLECharacteristicValueChange(event => {
              const characteristicId = event.characteristicId.toLowerCase()
              if (characteristicId === STATUS_UUID) this.handleStatus(event.value)
              if (characteristicId === WIFI_SCAN_UUID) this.handleScanChunk(event.value)
            })
            this.enableNotify(this.statusId, () => this.enableNotify(this.wifiScanId, () => this.setData({ status: '已连接，请输入 Wi-Fi 信息' })))
          }, fail: err => this.fail('读取配网特征失败', err)
        })
      }, fail: err => this.fail('读取蓝牙服务失败', err)
    })
  },

  enableNotify(characteristicId, done) {
    wx.notifyBLECharacteristicValueChange({
      deviceId: this.data.deviceId, serviceId: this.serviceId, characteristicId, state: true,
      success: done, fail: err => this.fail('无法订阅板卡状态通知', err)
    })
  },

  handleStatus(value) {
    const text = decodeBuffer(value)
    try {
      const data = JSON.parse(text)
      this.setData({ status: data.message || text })
      if (data.state === 'connected' || data.state === 'error') this.setData({ provisioning: false })
    } catch (_) { this.setData({ status: text }) }
  },

  handleScanChunk(value) {
    this.scanBytes = appendBytes(this.scanBytes, new Uint8Array(value))
    let newline = this.scanBytes.indexOf(10)
    while (newline >= 0) {
      const frame = this.scanBytes.slice(0, newline)
      this.scanBytes = this.scanBytes.slice(newline + 1)
      try {
        const data = JSON.parse(decodeBuffer(frame.buffer))
        if (data.type === 'wifi') {
          const networks = this.data.networks.filter(item => item.ssid !== data.ssid)
          networks.push(data); networks.sort((a, b) => b.signal - a.signal)
          this.setData({ networks })
        } else if (data.type === 'wifi_done') {
          this.setData({ scanningWiFi: false, status: `扫描完成，找到 ${data.count} 个 Wi-Fi` })
        } else if (data.type === 'wifi_error') {
          this.setData({ scanningWiFi: false, status: 'Wi-Fi 扫描失败' })
        }
      } catch (_) {}
      newline = this.scanBytes.indexOf(10)
    }
  },

  scanWiFi() {
    this.scanBytes = new Uint8Array(0)
    this.setData({ scanningWiFi: true, networks: [], status: '正在扫描附近 Wi-Fi…' })
    wx.writeBLECharacteristicValue({
      deviceId: this.data.deviceId, serviceId: this.serviceId, characteristicId: this.wifiScanId,
      value: utf8Buffer('scan\n'), writeType: 'write',
      fail: err => this.fail('无法请求板卡扫描 Wi-Fi', err)
    })
  },

  provision() {
    if (!this.data.ssid) return wx.showToast({ title: '请输入 Wi-Fi 名称', icon: 'none' })
    const bytes = new Uint8Array(utf8Buffer(JSON.stringify({ ssid: this.data.ssid, password: this.data.password }) + '\n'))
    const chunks = []
    for (let i = 0; i < bytes.length; i += 20) chunks.push(bytes.slice(i, i + 20).buffer)
    this.setData({ provisioning: true, status: '正在发送 Wi-Fi 信息…' })
    const write = index => {
      if (index === chunks.length) return this.setData({ status: '信息已发送，等待板卡连接 Wi-Fi…' })
      wx.writeBLECharacteristicValue({
        deviceId: this.data.deviceId, serviceId: this.serviceId, characteristicId: this.credentialsId,
        value: chunks[index], writeType: 'write',
        success: () => write(index + 1),
        fail: err => this.fail('发送 Wi-Fi 信息失败', err)
      })
    }
    write(0)
  },

  fail(message, error) {
    console.error(message, error || '')
    this.setData({ scanning: false, provisioning: false, status: message })
    wx.showToast({ title: message, icon: 'none' })
  }
})
