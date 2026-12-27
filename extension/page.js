(() => {
  const geo = navigator.geolocation, proto = Geolocation.prototype
  const { getCurrentPosition, watchPosition, clearWatch } = proto
  const watches = new Map()
  let state, ready, lastId = 0
  const started = new Promise(resolve => ready = resolve)

  window.addEventListener('message', function first(event) {
    if (event.data != 'rhinogps' || !event.ports.length) return
    event.stopImmediatePropagation()
    window.removeEventListener('message', first, true)
    event.ports[0].onmessage = ({ data }) => {
      state = data
      ready()
      watches.forEach(serve)
    }
  }, true)

  const make = (type, values) => Object.create(type.prototype, Object.fromEntries(
    Object.entries(values).map(([name, value]) => [name, { value, enumerable: true }])))

  function position() {
    const moving = state.speed > 0, timestamp = Date.now()
    const coords = {
      latitude: state.lat, longitude: state.lon, accuracy: state.accuracy, altitude: null, altitudeAccuracy: null,
      heading: moving ? state.heading : null, speed: moving ? state.speed : null
    }
    return make(GeolocationPosition, {
      coords: make(GeolocationCoordinates, { ...coords, toJSON: () => coords }), timestamp, toJSON: () => ({ coords, timestamp })
    })
  }

  const denied = () => make(GeolocationPositionError, { code: 1, message: 'User denied Geolocation' })

  // Brave on Windows says "prompt" for every site in the first seconds after it was started.
  // Asking then counts as ignored by the user, and after a few of those it blocks the site
  const settled = permission => new Promise(resolve => {
    permission.onchange = resolve
    setTimeout(resolve, state.started + 10000 - Date.now())
  })

  // the browser still asks the user, but its own search is stopped as soon as there is an answer
  async function allowed() {
    const permission = await navigator.permissions.query({ name: 'geolocation' })
    if (permission.state == 'prompt' && navigator.userAgent.includes('Windows')) await settled(permission)
    if (permission.state != 'prompt') return permission.state == 'granted'
    return new Promise(resolve => {
      const done = ok => {
        clearWatch.call(geo, id)
        resolve(ok)
      }
      const id = watchPosition.call(geo, () => done(true), error => done(error.code != 1))
      permission.onchange = () => done(permission.state == 'granted')
    })
  }

  async function serve(watch, id) {
    if (state.mode == 'Off') {
      watch.real ??= watchPosition.call(geo, watch.success, watch.error, watch.options)
      return
    }
    clearWatch.call(geo, watch.real)
    watch.real = null
    watch.allowed ??= allowed()
    const ok = await watch.allowed
    if (!watches.has(id) || state.mode == 'Off') return
    if (ok) return watch.success(position())
    watches.delete(id)
    watch.error?.(denied())
  }

  // anything the browser refuses itself goes straight to it
  const usable = (success, error) => isSecureContext && document.featurePolicy?.allowsFeature('geolocation') !== false &&
    typeof success == 'function' && (error == null || typeof error == 'function')

  proto.getCurrentPosition = function (success, error, options) {
    if (!usable(success, error)) return getCurrentPosition.apply(this, arguments)
    started.then(async () => {
      if (state.mode == 'Off') getCurrentPosition.call(geo, success, error, options)
      else if (await allowed()) success(position())
      else error?.(denied())
    })
  }

  proto.watchPosition = function (success, error, options) {
    if (!usable(success, error)) return watchPosition.apply(this, arguments)
    const id = ++lastId, watch = { success, error, options }
    watches.set(id, watch)
    started.then(() => watches.has(id) && serve(watch, id))
    return id
  }

  proto.clearWatch = function (id) {
    clearWatch.call(geo, watches.get(id)?.real)
    watches.delete(id)
  }
})()
