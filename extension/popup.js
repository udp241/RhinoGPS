const [spot, mode, power, panel] = ['spot', 'mode', 'power', 'panel'].map(id => document.getElementById(id))
const driver = chrome.runtime.connectNative('com.udp241.rhinogps')
let last = 'Fixed', wanted, timer

function describe(state) {
  if (state.mode == 'Fixed') return 'Fixed location'
  if (state.mode == 'Moving') return `Moving GPS, ${Math.round(state.speed * 3.6)} km/h`
  return 'Off, websites get the normal location'
}

function show(state) {
  power.disabled = !state.last
  power.checked = state.mode != 'Off'
  spot.textContent = state.last ? `${state.lat.toFixed(6)}, ${state.lon.toFixed(6)}` : ''
  mode.textContent = state.last ? describe(state) : "The RhinoGPS driver isn't running"
  last = state.last
}

driver.onMessage.addListener(state => {
  if (state.error) {
    mode.textContent = state.error
    power.checked = !power.checked
  } else if (!wanted || state.mode == wanted) {
    show(state)
  } else {
    return
  }
  wanted = null
  clearTimeout(timer)
})

driver.onDisconnect.addListener(() => {
  power.disabled = panel.disabled = true
  mode.textContent = "RhinoGPS isn't installed on this computer"
})

power.addEventListener('change', () => {
  wanted = power.checked ? last : 'Off'
  driver.postMessage({ mode: wanted })
  mode.textContent = power.checked ? 'Switching on...' : 'Switching off...'
  clearTimeout(timer)
  timer = setTimeout(() => mode.textContent = "The RhinoGPS driver doesn't answer", 5000)
})

panel.addEventListener('click', () => driver.postMessage({ panel: true }))
