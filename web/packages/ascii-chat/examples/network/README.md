# ACIP transport loopback

Run `npm install` and `npm run dev`. Use **Test WebSocket** or **Test WebRTC**
to send an ACIP ping and compare the returned bytes. The example gets the packet
type from the package's native network WASM. Vite hosts the local WebSocket
echo, and two browser peers exchange data directly over WebRTC.

Run `npx playwright install chromium` and `npm test` for both browser checks.
