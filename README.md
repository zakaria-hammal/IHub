# ihub

`ihub` is a lightweight C-based client–server framework for sending JSON messages over TCP or TLS connections.  
It mimics WebSocket-style communication but **does not fully implement the WebSocket protocol** — it’s intended for learning and prototyping only.

---

## 📁 Project structure
```
.
├── ihubserver.c
├── ihubserver.h
├── ihubclient.c
├── ihubclient.h
└── README.md
```

---

## 🚀 Overview

- **ihubserver** — a simple epoll-based server that accepts multiple clients and routes JSON messages based on an `"action"` field.
- **ihubclient** — a small client that connects to the server (over HTTP or HTTPS) and sends/receives JSON messages.
- Uses [cJSON](https://github.com/DaveGamble/cJSON) for JSON parsing and [OpenSSL](https://www.openssl.org/) for optional TLS.

---

## 🧱 Build

You’ll need:
- `gcc` (or any C11 compiler)
- `libssl-dev` and `libcjson-dev`

Example:
```bash
gcc yourserver.c ihubserver.c -o server -lssl -lcrypto -lcjson
gcc yourclient.c ihubclient.c -o client -lssl -lcrypto -lcjson
```

---

## ▶️ Run

Start the server:
```bash
./server
```

Start a client (example sketch):
```c
startConnection("http://127.0.0.1:8080/");
On("hello", hello_handler);
Invoke("sayHello", (char*[]){"Alice"}, 1);
```

---

## 💬 Message format

Messages are plain JSON:
```json
{
  "action": "sayHello",
  "params": ["Alice"]
}
```

Server responses:
```json
{
  "response": "Hello Alice!"
}
```

---

## ⚠️ Note

This project **does not fully implement the WebSocket protocol** — it uses a simplified handshake and raw JSON over TCP/TLS.  
It is meant for **educational and experimental use only**, not production deployment.

---

## Special Thanks
A heartfelt thank you to **[Idir Belfodil](https://github.com/SwagBoy3000)** for his invaluable support and encouragement during the developement of this project.
