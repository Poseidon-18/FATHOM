# FATHOM

**Field-deployable Affordable Tool for Hydrographic Observation and Mapping**

A low-cost, boat-mounted sonar logger (ESP32) and open pipeline that maps reservoir and lake beds, estimates remaining storage with a stated error range, and tracks silt over repeat surveys.

eYIC Problem #54 (Bathymetry) · SDG 6: Clean Water and Sanitation

## The problem

India's water storage is silting up, but surveys are rare, results sit in closed PDF reports, and uncertainty is rarely stated. FATHOM asks:

> Where did our storage go, and how sure are we?

## How it works

1. **Logger (hardware):** an ESP32 with an underwater sonar transducer, GNSS receiver, IMU (boat tilt) and water-temperature probe. It sends depth pings, position, tilt and temperature to the backend.
2. **Backend (this repo):** a FastAPI service that filters the pings, computes average depth, ping spread and a confidence class (HIGH / MEDIUM / LOW), saves each reading to CSV and uploads it to Firebase Realtime Database.
3. **Dashboard (coming soon):** a live console and a survey report with a depth map, confidence layer, capacity curve and downloads.

## Backend setup

```bash
python3 -m venv .venv
source .venv/bin/activate
pip install -r requirements.txt
```

Put your Firebase service account key in the project folder as `serviceAccountKey.json`. It is gitignored. Never commit it.

Edit the configuration block at the top of `backend.py` (`USER_UID`, `DATABASE_URL`, `DEVICE_ID`), then run:

```bash
uvicorn backend:app --host 0.0.0.0 --port 8000
```

## API

| Method | Route | Purpose |
|---|---|---|
| GET | `/` | Service check |
| GET | `/api/health` | Health status |
| POST | `/api/readings` | Receive a reading from the logger |
| GET | `/api/readings` | Full reading history from Firebase |
| GET | `/api/latest` | Latest reading |
| DELETE | `/api/readings` | Delete all readings in Firebase |

## Firebase structure

```
users/<uid>/FATHOM/<device_id>/latest     newest reading
users/<uid>/FATHOM/<device_id>/history    every reading
```

Fields: `timestamp, depth, ping_spread, good_pings, confidence, boat_tilt, water_temp, latitude, longitude, gps_hdop` (depth in cm).

## Status

Hardware, ESP32 firmware and backend are working. Dashboard is in progress.

## Disclaimer

This is a student engineering prototype. It is not a certified hydrographic survey and should not be used for dam-safety or dredging decisions without professional validation.

## License

MIT. See [LICENSE](LICENSE).