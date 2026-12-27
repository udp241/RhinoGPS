let driver

function connect() {
  driver = chrome.runtime.connectNative('com.udp241.rhinogps')
  driver.onMessage.addListener(update)
  driver.onDisconnect.addListener(async () => {
    driver = null
    const { state } = await chrome.storage.session.get('state')
    if (!state) update({ mode: 'Off' })
    chrome.alarms.create('connect', { delayInMinutes: 0.5 })
  })
}

async function update(state) {
  const off = state.mode == 'Off'
  const { started = Date.now() } = await chrome.storage.session.get('started')
  chrome.storage.session.set({ started, state: { ...state, started } })
  chrome.action.setBadgeText({ text: off ? '' : 'on' })
  chrome.action.setTitle({ title: off ? 'RhinoGPS is off' : `RhinoGPS: ${state.lat}, ${state.lon}` })
}

chrome.storage.session.setAccessLevel({ accessLevel: 'TRUSTED_AND_UNTRUSTED_CONTEXTS' })
chrome.action.setBadgeBackgroundColor({ color: '#3c78c8' })
chrome.runtime.onStartup.addListener(() => {})
chrome.runtime.onInstalled.addListener(() => {})
chrome.runtime.onUpdateAvailable.addListener(() => chrome.runtime.reload())
chrome.alarms.onAlarm.addListener(() => driver || connect())
connect()
