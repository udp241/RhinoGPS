const { port1, port2 } = new MessageChannel()
const send = state => state && port1.postMessage(state)
const refresh = () => chrome.storage.session.get('state').then(items => send(items.state))

window.postMessage('rhinogps', '*', [port2])
refresh()
chrome.storage.session.onChanged.addListener(changes => send(changes.state?.newValue))
window.addEventListener('pageshow', event => event.persisted && refresh())
