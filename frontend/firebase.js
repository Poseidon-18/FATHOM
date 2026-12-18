import { initializeApp } from "https://www.gstatic.com/firebasejs/10.14.1/firebase-app.js";
import { getDatabase, ref, onValue } from "https://www.gstatic.com/firebasejs/10.14.1/firebase-database.js";
const firebaseConfig = {
  apiKey: "AIzaSyAH8DJXE4Ak6NdpATl9FZ5EL5nD8PItd1w",
  authDomain: "fathom-b6262.firebaseapp.com",
  databaseURL: "https://fathom-b6262-default-rtdb.asia-southeast1.firebasedatabase.app",
  projectId: "fathom-b6262",
  storageBucket: "fathom-b6262.firebasestorage.app",
  messagingSenderId: "264806537634",
  appId: "1:264806537634:web:1234567890abcdef"
};

const app = initializeApp(firebaseConfig);

export const db = getDatabase(app);