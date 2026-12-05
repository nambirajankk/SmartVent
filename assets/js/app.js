// ==================================================
    // FIREBASE CONFIGURATION
    // ==================================================

    const firebaseConfig = {
      apiKey: "AIzaSyCAps4vp5mm65Jm4jeWus2DX7ptoYRYCtI",
      authDomain: "smartvent-2afe0.firebaseapp.com",
      databaseURL: "https://smartvent-2afe0-default-rtdb.firebaseio.com",
      projectId: "smartvent-2afe0",
      appId: "1:775238163331:web:1934c5b43f1895142334b6"
    };

    const DEMO = new URLSearchParams(location.search).get('demo') === '1';

    const $ = id => document.getElementById(id);

    const num = v =>
      (typeof v === 'number' && isFinite(v)) ? v : null;

    const fmt = (v, d = 0, u = '') => {
      v = num(v);
      return v === null ? '--' : v.toFixed(d) + u;
    };

    const S = {
      sensors: {},
      fan: {},
      diag: {},
      blockage: {},
      cal: {},
      control: {},
      hist: [],
      events: []
    };

    const liveBy = {
      40: null,
      70: null,
      100: null
    };

    let lastRx = 0;
    let dbConnected = false;
    let metric = 'humidity';
    let range = 0;

    const LABELS = {
      humidity: 'Humidity (%)',
      temperature: 'Temperature (°C)',
      current_mA: 'Current (mA)',
      rpm: 'RPM'
    };

    // ==================================================
    // TIMESTAMP HANDLING
    // ==================================================

    function timestampMs(value) {

      const n = num(value);

      if (n === null || n <= 0) return null;

      return n < 1e12 ? n * 1000 : n;
    }

    // ==================================================
    // CHARTS
    // ==================================================

    if (typeof Chart === 'undefined') {
      $('histNote').textContent = 'Chart.js failed to load. Check internet connection.';
      throw new Error('Chart.js library unavailable');
    }

    const lineChart = new Chart($('lineC'), {

      type: 'line',

      data: {
        labels: [],
        datasets: [{
          label: '',
          data: [],
          borderColor: '#4f8cff',
          backgroundColor: 'rgba(79,140,255,.12)',
          fill: true,
          tension: .3,
          pointRadius: 2,
          borderWidth: 2,
          spanGaps: false
        }]
      },

      options: {
        responsive: true,
        maintainAspectRatio: false,
        animation: false,

        plugins: {
          legend: { display: false }
        },

        scales: {
          x: {
            ticks: { maxTicksLimit: 6 }
          }
        }
      }

    });

    const sigChart = new Chart($('sigC'), {

      type: 'bar',

      data: {
        labels: ['40 %', '70 %', '100 %'],

        datasets: [
          {
            label: 'Clean (mA)',
            data: [],
            backgroundColor: '#a1e3cb'
          },
          {
            label: 'Live (mA)',
            data: [],
            backgroundColor: '#1c1c1c'
          }
        ]
      },

      options: {
        responsive: true,
        maintainAspectRatio: false,
        animation: false,

        plugins: {
          legend: { position: 'bottom' }
        }
      }

    });

    // ==================================================
    // HISTORY GRAPH
    // ==================================================

    function renderChart() {

      let rows = [...S.hist];

      rows.sort((a, b) => {

        const ta = timestampMs(a.ts);
        const tb = timestampMs(b.ts);

        if (ta !== null && tb !== null) {
          return ta - tb;
        }

        return 0;
      });

      const now = Date.now();

      if (range) {

        rows = rows.filter(r => {

          const ts = timestampMs(r.ts);

          return ts !== null && ts >= now - range;

        });

      }

      const validRows = rows.filter(r => num(r[metric]) !== null);

      lineChart.data.labels = validRows.map((r, i) => {

        const ts = timestampMs(r.ts);

        return ts !== null
          ? new Date(ts).toLocaleTimeString([], {
            hour: '2-digit',
            minute: '2-digit'
          })
          : '#' + (i + 1);

      });

      lineChart.data.datasets[0].data =
        validRows.map(r => num(r[metric]));

      lineChart.data.datasets[0].label = LABELS[metric];

      lineChart.update('none');

      $('histNote').textContent = validRows.length
        ? validRows.length + ' readings displayed'
        : 'Waiting for history data. New readings are uploaded every 30 seconds.';

    }

    // ==================================================
    // EVENTS
    // ==================================================

    function renderEvents() {

      const ul = $('ev');

      ul.textContent = '';

      const events = [...S.events];

      events.sort((a, b) => {

        const ta = timestampMs(a.ts) || 0;
        const tb = timestampMs(b.ts) || 0;

        return tb - ta;

      });

      if (!events.length) {

        const li = document.createElement('li');

        li.textContent = 'No events recorded yet.';

        ul.append(li);

        return;
      }

      events.forEach(e => {

        const li = document.createElement('li');

        const severity = String(e.severity || 'info').toLowerCase();

        li.className = 'sev-' + severity;

        const b = document.createElement('b');

        b.textContent =
          (e.category || 'event') + ': ' +
          (e.text || 'No description');

        const sm = document.createElement('small');

        const ts = timestampMs(e.ts);

        sm.textContent =
          (ts !== null ? new Date(ts).toLocaleString() + ' · ' : '') +
          severity.toUpperCase();

        li.append(b, sm);

        ul.append(li);

      });

    }

    // ==================================================
    // DASHBOARD RENDER
    // ==================================================

    function render() {

      const s = S.sensors;
      const f = S.fan;
      const d = S.diag;
      const c = S.control;
      const blockage = S.blockage;

      const rh = num(s.humidity);

      const rhOk = rh !== null && rh >= 0 && rh <= 100;

      $('rh').textContent =
        rhOk ? rh.toFixed(1) + ' %' : '--';

      $('t').textContent =
        fmt(s.temperature, 1, ' °C');

      $('spd').textContent =
        fmt(f.pwm, 0, ' %');

      $('fanState').textContent =
        f.state || '--';

      $('rpm').textContent =
        num(s.rpm) !== null
          ? Math.round(s.rpm) + ' RPM'
          : '--';

      $('i').textContent =
        fmt(s.current_mA, 0, ' mA');

      $('wh').textContent =
        fmt(s.energy_Wh, 3, ' Wh');

      // Diagnostics

      const lvl = d.level;
      const chip = $('diagChip');

      const map = {
        OK: ['Airflow OK', 'ok'],
        MILD: ['Current deviation detected', 'warn'],
        SEVERE: ['Severe current deviation', 'bad']
      };

      const [txt, cls] = map[lvl] || ['Calibrating', ''];

      chip.textContent = txt;
      chip.className = cls;

      $('bSevere').className =
        'banner' + (lvl === 'SEVERE' ? ' bad' : '');

      $('bFault').className =
        'banner' + (d.fault === true ? ' warn' : '');

      $('dev').textContent =
        'Current deviation: ' + fmt(d.devPct, 1, ' %');

      // Blockage status

            const blockageType = blockage.type || 'NORMAL';
      const blocked = blockage.detected === true;

      const NAMES = {
        NORMAL: 'Normal',
        MECHANICAL_BLOCKAGE: 'Mechanical blockage',
        FAN_FAILURE: 'Fan failure',
        POSSIBLE_OBSTRUCTION: 'Possible obstruction'
      };

      const bName = NAMES[blockageType] || blockageType;

      $('bBlock').textContent = 'Fan fault detected: ' + bName;
      $('bBlock').className = 'banner' + (blocked ? ' bad' : '');

      $('blockageNote').textContent =
        'RPM deviation: ' + fmt(blockage.rpmDevPct, 1, ' %') +
        '\nFan condition: ' + bName;

      if (blocked) {
        chip.textContent = bName;
        chip.className = 'bad';
      }

      // Signature chart

      const p = num(f.pwm);
      const cur = num(s.current_mA);

      if (p !== null && p > 0 && cur !== null) {

        const b = [40, 70, 100].reduce((a, x) =>
          Math.abs(x - p) < Math.abs(a - p) ? x : a
        );

        liveBy[b] = cur;

      }

      const clean = (S.cal && S.cal.clean_mA) || {};

      sigChart.data.datasets[0].data =
        [40, 70, 100].map(k => num(clean[k]));

      sigChart.data.datasets[1].data =
        [40, 70, 100].map(k => liveBy[k]);

      sigChart.update('none');

      $('calNote').textContent =
        Object.keys(clean).length
          ? ''
          : 'No calibration data yet (SmartVent/cal/clean_mA).';

      // Control panel

      const m = c.mode;
      const manual = m === 'MANUAL';

      $('mAuto').classList.toggle('on', m === 'AUTO');
      $('mMan').classList.toggle('on', manual);

      $('slider').disabled = !manual;

      document.querySelectorAll('[data-p]').forEach(b => {
        b.disabled = !manual;
      });

      if (
        document.activeElement !== $('slider') &&
        num(c.targetPwm) !== null
      ) {

        $('slider').value = c.targetPwm;

        $('sv').textContent = c.targetPwm + ' %';

      }

      $('cmd').textContent =
        'Commanded: ' + (m || '--') +
        ' · ' + fmt(c.targetPwm, 0, ' %') +
        ' | Measured: ' + fmt(f.pwm, 0, ' %') +
        ' · ' +
        (num(s.rpm) !== null
          ? Math.round(s.rpm) + ' RPM'
          : 'RPM n/a');

      renderChart();

      renderEvents();

    }

    // ==================================================
    // CONNECTION STATUS
    // ==================================================

    setInterval(() => {

      const p = $('conn');

      if (DEMO) {

        p.textContent = 'DEMO DATA';
        p.className = 'pill warn';

        return;
      }

      if (!dbConnected) {

        p.textContent = 'Disconnected from Firebase';
        p.className = 'pill bad';

        return;
      }

      if (!lastRx) {

        p.textContent = 'Waiting for data...';
        p.className = 'pill';

        return;
      }

      const age = (Date.now() - lastRx) / 1000;

      if (age > 60) {

        p.textContent =
          'No new data for ' + Math.round(age) + ' s';

        p.className = 'pill';

      } else {

        p.textContent =
          'Live · updated ' + new Date(lastRx).toLocaleTimeString();

        p.className = 'pill ok';

      }

    }, 1000);

    // ==================================================
    // UI BUTTONS
    // ==================================================

    const setOn = (sel, el) => {

      document.querySelectorAll(sel).forEach(b => {
        b.classList.toggle('on', b === el);
      });

    };

    document.querySelectorAll('[data-m]').forEach(b => {

      b.onclick = () => {

        metric = b.dataset.m;

        setOn('[data-m]', b);

        renderChart();

      };

    });

    document.querySelectorAll('[data-r]').forEach(b => {

      b.onclick = () => {

        range = +b.dataset.r;

        setOn('[data-r]', b);

        renderChart();

      };

    });

    // ==================================================
    // DEMO MODE
    // ==================================================

    function startDemo() {

      $('signBtn').style.display = 'none';

      const now = Date.now();

      S.hist = Array.from({ length: 60 }, (_, i) => ({

        ts: now - (60 - i) * 30000,

        humidity: 62 + 16 * Math.sin(i / 6),

        temperature: 31 + Math.sin(i / 9),

        current_mA: 60 + 30 * Math.sin(i / 6),

        rpm: 800 + 300 * Math.sin(i / 6)

      }));

      S.events = [

        {
          ts: now - 120000,
          category: 'fan',
          severity: 'info',
          text: 'Fan started'
        },

        {
          ts: now - 600000,
          category: 'system',
          severity: 'info',
          text: 'Demo event'
        }

      ];

      const tick = () => {

        const t = Date.now() / 1000;

        const rh = 62 + 16 * Math.sin(t / 40);

        const pwm =
          rh >= 76 ? 100 :
            rh >= 66 ? 70 :
              rh >= 60 ? 40 : 0;

        S.sensors = {

          temperature: 31.5 + Math.sin(t / 90),

          humidity: rh,

          current_mA: pwm * 1.6 + 20 + Math.random() * 4,

          rpm: pwm * 20,

          energy_Wh: (t % 1000) / 1000

        };

        S.fan = {

          state: pwm ? 'RUN' : 'IDLE',

          pwm,

          running: pwm > 0

        };

        S.diag = {

          level: 'OK',

          devPct: 2.1,

          fault: false

        };

        S.blockage = {

          detected: false,

          status: 'NORMAL',

          type: 'NORMAL',

          currentDevPct: 2.1

        };

        S.cal = {

          clean_mA: {

            40: 84,

            70: 132,

            100: 180

          }

        };

        S.control = {

          mode: 'AUTO',

          targetPwm: pwm

        };

        lastRx = Date.now();

        render();

      };

      tick();

      setInterval(tick, 2000);

    }

    // ==================================================
    // FIREBASE
    // ==================================================

    async function startFirebase() {

      const cfgBanner = $('bCfg');

      if (String(firebaseConfig.apiKey).startsWith('PASTE')) {

        cfgBanner.className = 'banner warn';

        render();

        return;

      }

      const errH = e => {

        console.error('[Firebase error]', e);

        cfgBanner.textContent =
          'Firebase error: ' + (e.message || e);

        cfgBanner.className = 'banner warn';

      };

      try {

        const base =
          'https://www.gstatic.com/firebasejs/10.12.2/';

        const [A, D, U] = await Promise.all([

          import(base + 'firebase-app.js'),

          import(base + 'firebase-database.js'),

          import(base + 'firebase-auth.js')

        ]);

        const app = A.initializeApp(firebaseConfig);

        const db = D.getDatabase(app);

        const auth = U.getAuth(app);

        const R = p => D.ref(db, 'SmartVent/' + p);

        // Firebase connection

        D.onValue(
          D.ref(db, '.info/connected'),
          s => {

            dbConnected = s.val() === true;

            console.log('Firebase connected:', dbConnected);

          },
          errH
        );

        // Live sensors

        D.onValue(
          R('sensors'),
          s => {

            S.sensors = s.val() || {};

            if (s.exists()) lastRx = Date.now();

            console.log('Sensors received:', S.sensors);

            render();

          },
          errH
        );

        // Fan

        D.onValue(
          R('fan'),
          s => {

            S.fan = s.val() || {};

            render();

          },
          errH
        );

        // Diagnostics

        D.onValue(
          R('diag'),
          s => {

            S.diag = s.val() || {};

            render();

          },
          errH
        );

        // Blockage

        D.onValue(
          R('blockage'),
          s => {

            S.blockage = s.val() || {};

            console.log('Blockage received:', S.blockage);

            render();

          },
          errH
        );

        // Calibration

        D.onValue(
          R('cal'),
          s => {

            S.cal = s.val() || {};

            render();

          },
          errH
        );

        // Control

        D.onValue(
          R('control'),
          s => {

            S.control = s.val() || {};

            render();

          },
          errH
        );

        // ==================================================
        // HISTORY LISTENER
        // ==================================================

        D.onValue(

          D.query(
            R('history'),
            D.orderByKey(),
            D.limitToLast(300)
          ),

          s => {

            S.hist = [];

            s.forEach(c => {

              const value = c.val();

              if (value && typeof value === 'object') {

                S.hist.push(value);

              }

            });

            console.log(
              'History records received:',
              S.hist.length
            );

            renderChart();

          },

          errH

        );

        // ==================================================
        // EVENTS LISTENER
        // ==================================================

        D.onValue(

          D.query(
            R('events'),
            D.orderByKey(),
            D.limitToLast(50)
          ),

          s => {

            S.events = [];

            s.forEach(c => {

              const value = c.val();

              if (value && typeof value === 'object') {

                S.events.push(value);

              }

            });

            console.log(
              'Events received:',
              S.events.length
            );

            renderEvents();

          },

          errH

        );

        // ==================================================
        // AUTHENTICATION
        // ==================================================

        U.onAuthStateChanged(auth, u => {

          $('ctl').style.display =
            u ? 'block' : 'none';

          $('signBtn').textContent =
            u ? 'Sign out' : 'Sign in';

        });

        $('signBtn').onclick = () => {

          if (auth.currentUser) {

            U.signOut(auth);

          } else {

            $('dlg').showModal();

          }

        };

        $('cancelSign').onclick = () => {

          $('dlg').close();

        };

        $('goSign').onclick = () => {

          U.signInWithEmailAndPassword(
            auth,
            $('em').value,
            $('pw').value
          )

            .then(() => {

              $('pw').value = '';

              $('authErr').textContent = '';

              $('dlg').close();

            })

            .catch(e => {

              $('authErr').textContent = e.message;

            });

        };

        // ==================================================
        // CONTROL WRITES
        // ==================================================

        const setCtl = (k, v) => {

          D.set(R('control/' + k), v).catch(errH);

        };

        $('mAuto').onclick = () => {

          setCtl('mode', 'AUTO');

        };

        $('mMan').onclick = () => {

          setCtl('mode', 'MANUAL');

        };

        let tmr;

        $('slider').oninput = e => {

          $('sv').textContent = e.target.value + ' %';

          clearTimeout(tmr);

          tmr = setTimeout(() => {

            setCtl('targetPwm', +e.target.value);

          }, 300);

        };

        document.querySelectorAll('[data-p]').forEach(b => {

          b.onclick = () => {

            $('slider').value = b.dataset.p;

            $('sv').textContent = b.dataset.p + ' %';

            setCtl('targetPwm', +b.dataset.p);

          };

        });

        console.log('SmartVent Firebase initialized successfully.');

      } catch (e) {

        errH(e);

      }

    }

    // ==================================================
    // START
    // ==================================================

    render();

    if (DEMO) {

      startDemo();

    } else {

      startFirebase();

    }
