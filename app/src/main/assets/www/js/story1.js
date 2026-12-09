// DEAD AIR — story, chapters 1-10.
var E = 'ELIAS', RY = 'REYES', HW = 'HALLOWAY', CP = 'CAPT. HOLLIS', AM = 'DR. AMES', LP = 'LOU PENNER', CL = 'CLARA', HO = 'HENRY OSTROW', AD = 'ADA MORENO', RF = 'REFLECTION';
function DOOR(x, to, tx, label, o) { return Object.assign({ k: 'door', x: x, w: 22, to: to, tx: tx, label: label || 'Door' }, o || {}); }
function ARCH(x, to, tx, label, o) { return Object.assign({ k: 'arch', x: x, w: 24, to: to, tx: tx, label: label || 'Go on' }, o || {}); }
function PATH(x, to, tx, label, o) { return Object.assign({ x: x, w: 24, to: to, tx: tx, label: label || 'Follow the path' }, o || {}); }
function HIDE(x, label) { return { k: 'hide', x: x, w: 22, hide: true, label: label || 'Wardrobe' }; }
function NOTE(x, label, title, text, o) { return Object.assign({ k: 'note', x: x, y: 96, w: 12, label: label, use: [{ note: text, title: title }] }, o || {}); }
function NPC(name, x, label, use, o) { return Object.assign({ npc: name, x: x, w: 14, label: label, use: use }, o || {}); }
function TAPE(title, text) { return { tape: text, title: title }; }
function IT(id, name, desc) { return { item: { id: id, name: name, desc: desc } }; }

// ============================== CHAPTER 1 ==============================
CHAPTERS.push({
  title: 'Channel Zero', music: 'rain',
  intro: [
    { shot: 'rain_city' }, { lightning: true },
    'Greywater. November, 1989.',
    'It has rained for nineteen days. The river is up. The radio says the city sinks an inch every year.',
    "My name is Elias Marr. Detective, Greywater P.D., Precinct 9. Homicide.",
    { shot: 'apartment_tv' }, { sfx: 'static' },
    '3:12 AM. The television turned itself on again.',
    'Third night in a row. Channel zero. Nothing broadcasts on channel zero.'
  ],
  start: { room: 'apt', x: 230 },
  obj: 'Find out why the TV keeps turning on.',
  rooms: {
    apt: {
      name: "Elias's apartment", theme: 'apartment', w: 480, dark: 0.72, music: 'rain',
      props: [{ k: 'window', x: 60, curtain: true }, { k: 'sofa', x: 110 }, { k: 'lamp', x: 172, off: true }, { k: 'shelf', x: 300 }, { k: 'desk', x: 380, phone: true }],
      objs: [
        DOOR(14, 'kitchen', 280, 'Kitchen'),
        DOOR(448, 'hall', 40, 'Hallway'),
        { k: 'tv', x: 196, w: 22, on: true, eye: true, vcr: true, label: 'Television', use: [
          'Static. Snow. Somewhere inside the hiss, a shape that might be an eye.',
          'I pulled the plug two nights ago. It is still unplugged.',
          { if: 'tape001', then: [], else: [{ obj: 'Something was pushed under the front door. Check the hallway.' }, "I hear something slide across the floor out in the hallway."] }
        ] },
        { k: 'frame', x: 240, y: 56, w: 22, face: true, label: 'Photograph', use: [
          'Clara. My little sister. June 2nd, 1964 – July 19th, 1971.',
          'She was seven. I was ten. Summer camp at Lake Wren.',
          "Everyone says I let go of her hand. I don't remember. I've spent eighteen years and a lot of my salary on a psychiatrist trying not to remember."
        ] },
        { x: 382, w: 30, label: 'Desk drawer', once: true, use: [IT('revolver', '.38 revolver', 'My old service revolver. Five rounds. I keep it in the drawer so I don\'t keep it under my pillow.'), "My spare revolver. I take it. Just in case."] },
        { x: 410, w: 14, label: 'Tape deck', lock: 'tape001', lockMsg: ["My tape deck. Nothing to play on it."], use: [
          { sfx: 'tape' }, { music: 'musicbox' },
          TAPE('NO. 001 — FOR THE DETECTIVE', "[hiss]\n\nHello, Elias. You don't know me. You've known me for years.\n\nI keep an archive. Every tape is a person. Every person is a sin.\n\nThe first one is ready. He has been waiting at the water for eighteen years.\n\nFind me between the stations. One-oh-one point three.\n\nDon't be late. You were late once before."),
          { music: 'rain' }, [E, '..."Late once before."'], { set: 'heard1' }, { obj: 'Tune the kitchen radio to 101.3 MHz.' }
        ] }
      ],
      first: ["Rain on the glass. The hum of the set. I haven't slept more than two hours a night in a week.", "Hold B to move faster. Press A to examine things."]
    },
    kitchen: {
      name: 'Kitchen', theme: 'apartment', w: 320, dark: 0.75,
      props: [{ k: 'fridge', x: 40 }, { k: 'sink', x: 80 }, { k: 'table', x: 150, w: 40 }, { k: 'bulb', x: 170, y: 50, off: true }, { k: 'window', x: 220, y: 40, w: 26, h: 36 }],
      objs: [
        DOOR(280, 'apt', 40, 'Living room'),
        { k: 'radio', x: 160, w: 20, label: 'Radio', use: [{ if: 'heard1', then: [
          { puzzle: { type: 'tuner', title: 'ZENITH TRANSOCEANIC', hint: 'Tune slowly. Something is speaking between the stations.', target: 101.3, message: 'KESSLER. CANAL STREET BATHHOUSE. THE WATER IS LIVE. HURRY, DETECTIVE.' }, ok: [
            [E, 'Kessler. The bathhouse on Canal Street.'], { sfx: 'phone' }, { shot: 'black' },
            'I call it in. Dispatch puts me through to my partner.',
            [RY, 'Marr? It\'s four in the morning.'],
            [E, 'Dana. I need a car at the Canal Street bathhouse. Maybe an ambulance. Probably a coroner.'],
            [RY, 'How do you know?'],
            [E, 'The radio told me.'],
            [RY, '...I\'ll meet you there. Don\'t go in alone, Eli.'],
            "I'm already putting on my coat.", { end: true }
          ] }
        ], else: ['An old Zenith radio. These days it only gets static and sermons.'] }] },
        { x: 50, w: 20, label: 'Refrigerator', use: ['Milk that expired in October. Three eggs. A bottle of something I promised Dr. Halloway I had thrown out.'] },
        { x: 82, w: 18, label: 'Sink', use: ['The faucet drips. It sounds like footsteps if I listen too long.'] }
      ]
    },
    hall: {
      name: 'Hallway', theme: 'apartment', w: 420, dark: 0.82,
      props: [{ k: 'bulb', x: 120, y: 46, flick: true }, { k: 'frame', x: 280, y: 60, c: '#3a2a2a' }],
      objs: [
        DOOR(20, 'apt', 430, 'Living room'),
        DOOR(180, 'bedroom', 40, 'Bedroom'),
        DOOR(380, 'hall', 360, 'Front door', { lock: 'never', lockMsg: ['I look through the peephole. Nobody there. Nobody ever is.'] }),
        { k: 'cassette', x: 350, w: 14, label: 'Something on the floor', once: true, use: [
          { sfx: 'stinger' }, 'A cassette tape. Someone slid it under my door.',
          IT('tape001', 'Cassette No. 001', "A cassette. Hand-written label in red ink: 'NO. 001 — FOR THE DETECTIVE'."),
          { obj: 'Play the tape on the deck in the living room.' }
        ] }
      ],
      trig: [{ x: 250, w: 10, run: [{ flicker: 1.5 }, { killer: { x: 400, mode: 'stand', dir: -1 } }, { sfx: 'heartbeat' }, { wait: 1.2 }, { flicker: 0.6 }, { killer: null }, "...For a second, I thought someone was standing by the front door.", 'Just my coat on the hook. I don\'t own a coat hook.'] }]
    },
    bedroom: {
      name: 'Bedroom', theme: 'apartment', w: 320, dark: 0.8,
      props: [{ k: 'bed', x: 60 }, { k: 'window', x: 250, y: 36 }],
      objs: [
        DOOR(14, 'hall', 200, 'Hallway'),
        HIDE(150, 'Wardrobe'),
        { k: 'dollhouse', x: 200, w: 24, label: "Clara's dollhouse", use: ["Clara's dollhouse. Mom gave it to me after the funeral. I don't know why I kept it.", 'One of the little doors is open. I always keep it closed.'] }
      ],
      trig: [{ x: 120, w: 10, run: ['My wardrobe. Big enough to hide in. I used to, as a kid.', 'Press UP at a wardrobe to hide. Any direction to come out.'] }]
    }
  }
});

// ============================== CHAPTER 2 ==============================
CHAPTERS.push({
  title: 'The Bath House', music: 'rain',
  intro: [{ shot: 'car_night' }, 'Canal Street. The old municipal bathhouse, closed since the flood of \'78.', 'Every window is dark. Except they aren\'t dark. They flicker. Blue-white. Like a television.'],
  start: { room: 'street', x: 60 }, obj: 'Meet Reyes outside the bathhouse.',
  rooms: {
    street: {
      name: 'Canal Street', theme: 'street', w: 400, rain: true, dark: 0.45,
      props: [{ k: 'car', x: 10, lights: true }, { k: 'streetlamp', x: 150, flick: true }, { k: 'fence', x: 250, w: 60 }],
      objs: [
        NPC('REYES', 210, 'Talk to Reyes', [{ if: 'met', then: [[RY, 'Inside, Eli. And don\'t touch anything wet.']], else: [
          [RY, 'You look like hell.'], [E, 'Good evening to you too, Detective Reyes.'],
          [RY, 'Patrol says the power company cut this block in \'79. But listen.'], { sfx: 'hum' }, 'A deep electrical hum, coming from inside.',
          [RY, 'Somebody spliced the bathhouse into the mains. I\'ll radio the utility and get a crew. You — wait for me.'],
          [E, 'He said he was still warm.'], [RY, 'Who said?'], 'I don\'t answer. I go inside.', { set: 'met' }, { obj: 'Search the bathhouse.' }
        ] }], { dir: -1 }),
        DOOR(340, 'lobby', 30, 'Bathhouse', { facade: 'brick', sign: '#2a8a8a', lock: 'met', lockMsg: ['Reyes is waving me over first.'] })
      ]
    },
    lobby: {
      name: 'Bathhouse lobby', theme: 'bath', w: 380, dark: 0.82,
      props: [{ k: 'booth', x: 60 }, { k: 'bulb', x: 200, flick: true }, { k: 'poster', x: 110, y: 62 }],
      objs: [
        DOOR(10, 'street', 330, 'Street'),
        DOOR(240, 'boiler', 30, 'Boiler room'),
        DOOR(340, 'pool', 30, 'Pool hall'),
        NOTE(140, 'Note on the wall', 'MAINTENANCE — 1977', "To whoever has the night shift:\n\nThe pool lights run on the EVEN breakers. The ODD breakers keep the pumps alive — you kill the pumps and the whole place floods again.\n\nPool goes dark = even ones off. Everything else stays up.\n\n— Sal")
      ]
    },
    boiler: {
      name: 'Boiler room', theme: 'warehouse', w: 320, dark: 0.86,
      props: [{ k: 'pipes', x: 30, n: 4, drip: true }, { k: 'barrel', x: 240 }, { k: 'bulb', x: 160, y: 40, flick: true, r: 50 }],
      objs: [
        DOOR(280, 'lobby', 230, 'Lobby'),
        { k: 'switchbox', x: 150, w: 20, id: 'box', label: 'Breaker panel', use: [{ if: 'power_off', then: ['The even breakers are off. The pumps still thrum.'], else: [
          { puzzle: { type: 'switches', title: 'BREAKER PANEL', hint: 'Six breakers. Someone has wired cables into every one.', n: 6, init: [1, 1, 1, 1, 1, 1], target: [1, 0, 1, 0, 1, 0], labels: ['I', 'II', 'III', 'IV', 'V', 'VI'], okMsg: 'POOL CIRCUIT DEAD' }, ok: [
            { sfx: 'hum' }, { set: 'power_off' }, { prop: { id: 'pool', live: false } }, { prop: { id: 'box', off: true } }, 'The hum dies. Somewhere far off, water stops singing.', { obj: 'Cross the pool hall.' }
          ] }
        ] }] }
      ]
    },
    pool: {
      name: 'Pool hall', theme: 'bath', w: 520, dark: 0.8,
      props: [{ k: 'pool', id: 'pool', x: 140, w: 260, live: true }, { k: 'flamp', x: 100, flick: true }, { k: 'flamp', x: 300, off: true }, { k: 'flamp', x: 470, flick: true }, { k: 'blood', x: 470, wall: true }],
      objs: [
        DOOR(10, 'lobby', 330, 'Lobby'),
        { k: 'body', x: 430, w: 30, label: 'The body', use: [
          { music: 'tension' }, 'A man in his forties, floating face-down at the shallow edge. Burn marks on his palms, like he held a live wire.',
          'His wallet: Martin Kessler. Insurance adjuster. Married. Two daughters.',
          'Tied to his wrist with a red ribbon: a cassette.', { set: 'body2' }
        ] },
        { k: 'cassette', x: 470, w: 12, label: 'Cassette', if: 'body2', once: true, use: [
          IT('tape002', 'Cassette No. 002', "'NO. 002 — M. KESSLER.' Tied with a red ribbon."),
          TAPE('NO. 002 — M. KESSLER', "Martin was going to confess.\n\nEighteen years of silence, and he found his conscience at the bottom of a bottle. He wrote letters. To a priest. To a newspaper. To you, Elias.\n\nSo I filled his bathhouse and I gave the water a voice. Two hundred and forty volts.\n\nHe floated. Like a leaf. Like she did.\n\nOne down. Keep listening."),
          { shot: 'bathhouse' }, 'Reyes finds me sitting on the wet tiles, the tape in my lap.',
          [RY, 'Eli? Eli. Who is "she"?'], [E, 'I don\'t know.'], 'That is the first lie I tell her.', { end: true }
        ] }
      ],
      trig: [
        { x: 110, w: 10, ifnot: 'power_off', run: ['The water is humming. Blue sparks crawl across the surface.', 'Someone wired the whole pool into the mains. If I step in, I\'m dead.', { obj: 'Find a way to cut the power.' }] },
        { x: 150, w: 240, ifnot: 'power_off', once: false, run: [{ sfx: 'static' }, { glitch: 1 }, { shake: 0.5 }, { die: 'ELECTROCUTED' }] }
      ]
    }
  }
});

// ============================== CHAPTER 3 ==============================
CHAPTERS.push({
  title: 'Precinct 9', music: 'drone',
  intro: [{ shot: 'precinct' }, 'Precinct 9. Fourth floor. The coffee is older than some of the officers.', 'By noon the papers have a name for him. They got it from a leak, of course. THE ARCHIVIST.'],
  start: { room: 'bullpen', x: 160 }, obj: 'Talk to Captain Hollis and Dr. Ames.',
  rooms: {
    bullpen: {
      name: 'Homicide — 4th floor', theme: 'office', w: 520, dark: 0.35,
      props: [{ k: 'window', x: 40 }, { k: 'desk', x: 90, typewriter: true }, { k: 'desk', x: 190, phone: true }, { k: 'flamp', x: 150 }, { k: 'flamp', x: 380 }, { k: 'cabinet', x: 460 }],
      objs: [
        DOOR(10, 'morgue', 280, 'Stairs to the morgue'),
        DOOR(490, 'hall', 30, 'Hallway'),
        { k: 'board', x: 300, w: 50, label: 'Evidence board', use: ['Photos. Red string. Martin Kessler, 44. No record. No enemies. Paid his taxes.', 'And one question in Reyes\' handwriting: WHY DID HE CALL ELI?'] },
        NPC('REYES', 260, 'Talk to Reyes', [[RY, 'The tapes are professional quality, Eli. Somebody dubbed them off a reel-to-reel. Lab says it\'s an expensive deck.'], [RY, 'And the voice on the radio... nobody else heard it. The station logs show nothing on 101.3.'], [E, 'I heard it.'], [RY, 'I know. That\'s what worries me.']]),
        NPC('CAPTAIN', 420, 'Captain Hollis', [{ if: 'photo', then: [
          [CP, 'A photo of a lake. Hidden in the tape.'], [E, 'Lake Wren. 1971. The night my sister died.'], [CP, '...Christ, Marr.'],
          [CP, 'Listen to me. Someone is using your grief as a road map. That makes you a victim, and victims don\'t work their own case.'],
          [CP, 'Go home. And keep your appointment with that shrink of yours. Thursday, isn\'t it?'], [E, 'Every Thursday for seventeen years.'], [CP, 'Then it\'s Thursday.'], { end: true }
        ], else: [
          [CP, 'Marr. The commissioner called me twice before breakfast.'], [CP, 'Get me something. Ames is downstairs with Kessler. Evidence locker has the tape.'],
          [CP, 'Code\'s the dedication day on the plaque in the hall. Month and day. Don\'t make me say it twice, I\'ve already forgotten it once.'], { set: 'cap1' }, { obj: 'Open the evidence room. The code is the month and day on the hallway plaque.' }
        ] }])
      ]
    },
    morgue: {
      name: 'Morgue', theme: 'asylum', w: 320, dark: 0.45,
      props: [{ k: 'flamp', x: 160, green: true, flick: true }, { k: 'cabinet', x: 30 }, { k: 'hbed', x: 200 }],
      objs: [
        DOOR(280, 'bullpen', 40, 'Stairs up'),
        { k: 'body', x: 120, w: 30, uncovered: true, label: 'Martin Kessler', use: ['Kessler\'s hands are black to the wrist. His face is calm. Too calm.'] },
        NPC('AMES', 90, 'Talk to Dr. Ames', [
          [AM, 'Cause of death: cardiac arrest from electrocution. That part is simple.'], [AM, 'This part isn\'t. There\'s chloral hydrate in his blood. A sedative.'],
          [E, 'He was drugged before he went in the water.'], [AM, 'Chloral hydrate is old-fashioned. Hospitals used it in the sixties. Psychiatric wards especially. Nobody prescribes it now.'],
          [AM, 'Your man knows medicine, Elias. And he\'s patient.'], { set: 'ames' }
        ], { dir: 1 })
      ]
    },
    hall: {
      name: 'Hallway', theme: 'office', w: 400, dark: 0.55,
      props: [{ k: 'flamp', x: 100, flick: true }, { k: 'flamp', x: 300 }, { k: 'poster', x: 200, y: 58 }],
      objs: [
        DOOR(10, 'bullpen', 480, 'Bullpen'),
        { x: 116, w: 20, k: 'frame', y: 60, c: '#6a5a30', label: 'Brass plaque', use: [{ note: 'GREYWATER POLICE DEPARTMENT\nPRECINCT 9\n\nDEDICATED MARCH 11, 1952\n\n"Vigilance Without Rest"', title: 'PLAQUE' }] },
        { k: 'keypad', x: 286, w: 12, label: 'Keypad', use: [{ if: 'ev_open', then: ['Unlocked.'], else: [{ puzzle: { type: 'keypad', title: 'EVIDENCE ROOM', hint: 'Month and day of dedication. Four digits.', code: '0311' }, ok: [{ set: 'ev_open' }, { sfx: 'door' }, 'The lock clunks open.'] }] }] },
        DOOR(310, 'evidence', 40, 'Evidence room', { metal: true, lock: 'ev_open', lockMsg: ['Locked. There\'s a keypad beside it.'] })
      ]
    },
    evidence: {
      name: 'Evidence room', theme: 'warehouse', w: 320, dark: 0.7,
      props: [{ k: 'shelf', x: 100 }, { k: 'shelf', x: 200 }, { k: 'bulb', x: 160, y: 40 }],
      objs: [
        DOOR(14, 'hall', 300, 'Hallway'),
        { k: 'cabinet', x: 260, w: 18, label: 'Kessler evidence box', once: true, use: [
          'The cassette, the ribbon, his wallet. I open the cassette shell with a pen knife.',
          'Folded inside, behind the tape reel: a tiny Polaroid.', IT('photo', 'Polaroid: a dock', "A Polaroid of a wooden dock at dusk. On the back, in faded blue pen: 'LAKE WREN — 7/19/71'."),
          { music: 'memory' }, [E, 'Lake Wren.'], 'The night Clara drowned.', { music: 'drone' },
          { flicker: 2 }, { sfx: 'stinger' }, { killer: { x: 40, mode: 'stand', dir: 1 } }, { wait: 1.4 }, { flicker: 0.8 }, { killer: null },
          '...Someone was standing in the doorway. Now there\'s no one.', { obj: 'Show the Polaroid to Captain Hollis.' }
        ] }
      ]
    }
  }
});

// ============================== CHAPTER 4 ==============================
CHAPTERS.push({
  title: 'Session', music: 'drone',
  intro: [{ shot: 'clinic' }, 'Thursday. 4 PM. The office of Dr. Victor Halloway, M.D.', 'He has been my psychiatrist since I was eleven years old. He is the only person alive who knows everything about me.'],
  start: { room: 'waiting', x: 60 }, obj: 'Go in for your session.',
  rooms: {
    waiting: {
      name: 'Waiting room', theme: 'clinic', w: 380, dark: 0.4,
      props: [{ k: 'sofa', x: 70 }, { k: 'lamp', x: 140 }, { k: 'frame', x: 200, y: 56, c: '#3a4a3a' }, { k: 'shelf', x: 250 }],
      objs: [
        { x: 10, w: 20, k: 'door', label: 'Exit', use: [{ if: 'session_done', then: ['I don\'t look back at the reels.', { end: true }], else: ['I came for my appointment. I should see the doctor.'] }] },
        DOOR(340, 'office', 40, "Dr. Halloway's office"),
        NOTE(180, 'Framed certificate', '', 'VICTOR A. HALLOWAY, M.D.\nBoard Certified in Psychiatry\n\nGreywater State Psychiatric Hospital\nResident, 1971 – 1976'),
        { k: 'radio', x: 262, w: 20, if: 'session_done', label: 'Reel recorder', use: ['A reel-to-reel recorder on the shelf, reels still turning. A strip of tape on the lid: "E.M. — SESSION 112".', 'He records our sessions. I never signed anything. I never asked.', 'I tell myself all doctors do this.'] }
      ]
    },
    office: {
      name: "Dr. Halloway's office", theme: 'clinic', w: 360, dark: 0.45,
      props: [{ k: 'window', x: 280, y: 34 }, { k: 'shelf', x: 40 }, { k: 'clock', x: 100 }, { k: 'chair', x: 150 }, { k: 'lamp', x: 250 }],
      objs: [
        DOOR(10, 'waiting', 320, 'Waiting room', { if: 'session_done' }),
        NPC('HALLOWAY', 210, 'Dr. Halloway', [{ if: 'session_done', then: [[HW, 'Go home, Elias. Sleep. Don\'t go looking for lakes.']], else: [
          [HW, 'Elias. Sit, please. You look tired.'], [E, 'Somebody is killing people and sending me tapes about it, Doc.'], [HW, 'I read the papers. "The Archivist." Dreadful name. And he\'s singled you out?'],
          [E, 'There was a photo. Lake Wren.'], 'His pen stops moving. Just for a second.',
          [HW, 'Then we should go back there. Together. The way we used to.'], [HW, 'Close your eyes. Count backwards with me, Elias. Ten.'], [E, '...Nine.'], [HW, 'Eight. Seven. You\'re very heavy now...'],
          { sfx: 'static' }, { glitch: 1 }, { fade: 'out', dur: 1.5 }, { goto: 'dream', x: 40 }
        ] }])
      ]
    },
    dream: {
      name: 'Camp Wren, 1971', theme: 'memory', w: 480, dark: 0.15, music: 'memory', tint: 'rgba(120,80,30,0.18)',
      props: [{ k: 'window', x: 30, city: false }, { k: 'bed', x: 90 }, { k: 'frame', x: 170, y: 52, c: '#ccc8a0' }, { k: 'frame', x: 200, y: 52, c: '#8090a0' }, { k: 'frame', x: 230, y: 52, c: '#a0b0c0' }],
      objs: [
        NPC('CLARA', 300, 'Clara', [[CL, 'Eli! You came back.'], [CL, 'Wind up my music box. You always do it wrong.'], [CL, 'Moon first. Then the bell for supper. Then the fish in the lake.'], [CL, 'And the key goes last. So nobody gets out.'], 'She giggles. Water drips from the hem of her dress.']),
        { k: 'dollhouse', x: 350, w: 24, label: "Clara's music box", use: [{ if: 'dream_open', then: ['It plays a lullaby I had forgotten I knew.'], else: [
          { puzzle: { type: 'sequence', title: 'MUSIC BOX', hint: 'Six little pictures on six little keys.', symbols: ['MOON', 'KEY', 'BELL', 'FISH', 'STAR', 'BIRD'], answer: [0, 2, 3, 1], wrongMsg: 'THE TUNE SOURS' }, ok: [{ set: 'dream_open' }, { music: 'musicbox' }, 'The lid opens. The tune plays. The cabin door creaks wide.'] }
        ] }] },
        DOOR(440, 'dock', 40, 'Cabin door', { lock: 'dream_open', lockMsg: ['The cabin door won\'t open. Clara is humming at me.'] })
      ],
      first: ['I am ten years old. The cabin smells of pine and mosquito spray.', 'This is a dream. Dr. Halloway calls it a "regression". It feels like a room I left the light on in.']
    },
    dock: {
      name: 'The dock', theme: 'lake', w: 420, dark: 0.55, music: 'memory', tint: 'rgba(120,80,30,0.15)',
      props: [{ k: 'dock', x: 120, w: 300, y: 148, water: true }, { k: 'boat', x: 330, y: 158 }],
      objs: [
        { k: 'ribbon', x: 300, w: 10, label: 'A red ribbon', once: true, use: [
          'Clara\'s hair ribbon, wet on the boards.', { shot: 'lake' }, 'And out on the water: the boat. Someone is rowing it. Someone tall.', 'A grown-up. Not me. I am on the shore. I am on the shore.',
          { shot: 'eye' }, { sfx: 'stinger' }, { glitch: 1.5 }, [HW, '...Elias. Elias. Come back now. Three, two, one.'], { shot: null }, { fade: 'out' },
          { goto: 'office', x: 170, dir: 1 }, { set: 'session_done' },
          [HW, 'You were gone a long time. You said a name. Clara.'], [E, 'There was a man in the boat, Doc. I wasn\'t on the dock. I was on the shore.'],
          'He takes off his glasses. Cleans them. Puts them back on.',
          [HW, 'Memory is a liar, Elias. We\'ve talked about this. You were ten. You held her hand on the dock and you let go.'], [HW, 'It wasn\'t your fault. But it was your hand.'],
          [HW, 'Same time next week.'], { obj: 'Leave the clinic.' }
        ] }
      ]
    }
  }
});

// ============================== CHAPTER 5 ==============================
CHAPTERS.push({
  title: 'The Clocktower', music: 'tension',
  intro: [{ shot: 'clocktower' }, { lightning: true }, '3:05 AM. The bells of St. Aldric\'s clocktower rang thirteen times.', 'They have been broken since 1960.', { shot: 'tape_closeup', label: 'NO. 003' }, 'Under my windshield wiper: a note. "Third floor. Mind the teeth."'],
  start: { room: 'base', x: 40 }, obj: 'Climb the clocktower.',
  rooms: {
    base: {
      name: 'Clocktower — ground floor', theme: 'tower', w: 360, dark: 0.7,
      props: [{ k: 'bulb', x: 140, y: 50, flick: true }, { k: 'crate', x: 240 }],
      objs: [
        { x: 10, w: 20, k: 'door', label: 'Exit', use: [{ if: 'tape003', then: [{ shot: 'clocktower' }, 'Reyes is waiting by the car, lights flashing blue on the wet stone.', [RY, 'I saw him on the roof, Eli. Just standing there in the rain. Then he was gone.'], [E, 'He was waiting for me.'], [RY, 'Why you?'], 'Three of six. He said three of six.', { end: true }], else: ['Judith Crane is up there somewhere.'] }] },
        NPC('REYES', 90, 'Talk to Reyes', [[RY, 'Judith Crane, 46. Taught choir at St. Aldric\'s. Watchman saw her go in at midnight. Nobody saw her come out.'], [RY, 'I\'ll hold the door. Anyone comes down these stairs who isn\'t you, I shoot.'], [RY, 'And Eli — the old clocks on every floor stopped tonight. All at different times. Watchman says that\'s never happened.']]),
        { k: 'clock', x: 200, w: 16, label: 'Grandfather clock (I)', use: ['The first clock. A brass plate: "I". Its hands are frozen at twenty past.', 'Twenty past. I make a note: 20.'] },
        DOOR(320, 'f1', 40, 'Stairs up')
      ]
    },
    f1: {
      name: 'Gear room', theme: 'tower', w: 400, dark: 0.82,
      props: [{ k: 'gear', x: 120, y: 70, r: 26 }, { k: 'gear', x: 170, y: 100, r: 18, rev: true, spd: 0.6 }, { k: 'gear', x: 270, y: 60, r: 30, spd: 0.2 }],
      objs: [
        DOOR(10, 'base', 300, 'Stairs down'),
        { k: 'clock', x: 330, w: 16, label: 'Wall clock (II)', use: ['The second clock: "II". Its hands have been bent by force into a quarter to.', 'Quarter to. 45.'] },
        DOOR(370, 'f2', 40, 'Stairs up')
      ]
    },
    f2: {
      name: 'The great wheel', theme: 'tower', w: 420, dark: 0.85, music: 'tension',
      props: [{ k: 'gear', x: 210, y: 76, r: 42, spd: 0.15, blood: true }, { k: 'blood', x: 200, w: 18 }, { k: 'blood', x: 230, wall: true }],
      objs: [
        DOOR(10, 'f1', 360, 'Stairs down'),
        { x: 186, w: 46, label: 'The great wheel', use: [{ sfx: 'metal' }, 'Judith Crane was tied to the great wheel with piano wire.', 'When the bells began to ring, the gears took her in. One tooth at a time.', 'I have been a homicide detective for six years. I have to look away.'] },
        NOTE(90, 'Torn diary page', 'J.C. — DIARY', "He knows. Martin is dead and I know it was him and he knows I know.\n\nIf anything happens, everything is in the belfry safe. It opens with the hours the three clocks died: the first clock, the second, then the belfry clock.\n\nGod forgive us. We were children too."),
        DOOR(390, 'belfry', 40, 'Stairs to the belfry')
      ]
    },
    belfry: {
      name: 'Belfry', theme: 'tower', w: 380, dark: 0.7,
      props: [{ k: 'clockface', x: 190, y: 62, r: 32 }, { k: 'window', x: 300, y: 40, w: 30, h: 40, city: false }],
      objs: [
        DOOR(10, 'f2', 360, 'Stairs down'),
        { x: 168, w: 44, label: 'Belfry clock (III)', use: ['The great clock face from behind. Its hands stand at five past.', 'Five past. 5.'] },
        { k: 'safe', x: 300, w: 24, label: 'Safe', use: [{ if: 'tape003', then: ['Empty now.'], else: [{ puzzle: { type: 'dial', title: 'BELFRY SAFE', hint: 'Three numbers. The hours the clocks died, in order.', combo: [20, 45, 5], max: 60 }, ok: [
          'Inside: letters, a rosary, and a cassette.', IT('tape003', 'Cassette No. 003', "'NO. 003 — J. CRANE.'"),
          TAPE('NO. 003 — J. CRANE', "Judith taught children to sing.\n\nIn the summer of 1971 she taught a whole town a new song. The boy let go. The boy let go. The boy let go.\n\nShe sang it to the sheriff. She sang it to your mother.\n\nTonight the clock sang for her. Every tooth a note.\n\nThree of six, Detective. You're getting warmer."),
          { lightning: true }, { sfx: 'stinger' }, 'Thunder. And in the flash, a figure at the window. Inside the window.',
          { obj: 'RUN. Get to the stairs!' }, { chase: { x: 400, speed: 54 } },
          'I take the stairs three at a time. Behind me, nothing. No footsteps. That\'s worse.', { obj: 'Get out of the tower.' }
        ] }] }] }
      ]
    }
  }
});

// ============================== CHAPTER 6 ==============================
CHAPTERS.push({
  title: 'Frequency', music: 'drone',
  intro: [{ shot: 'radio_tower' }, 'WGRY 1340 AM. "The Voice of the Valley." On the air all night, every night, since 1958.', 'The night host, Lou Penner, called the precinct. He asked for me by name.'],
  start: { room: 'lobby', x: 40 }, obj: 'Find Lou Penner.',
  rooms: {
    lobby: {
      name: 'WGRY — lobby', theme: 'radio', w: 360, dark: 0.55,
      props: [{ k: 'poster', x: 60, y: 56, c: '#5a3a3a' }, { k: 'poster', x: 90, y: 60, c: '#3a4a5a' }, { k: 'sofa', x: 140 }, { k: 'lamp', x: 210 }],
      objs: [DOOR(310, 'studio', 30, 'Studio A')]
    },
    studio: {
      name: 'Studio A', theme: 'radio', w: 420, dark: 0.55,
      props: [{ k: 'console', x: 140 }, { k: 'mic', x: 200 }, { k: 'onair', x: 150, on: true }, { k: 'shelf', x: 40 }],
      objs: [
        DOOR(10, 'lobby', 300, 'Lobby'),
        NPC('LOU', 250, 'Lou Penner', [{ if: 'lou1', then: [[LP, 'Check the log, Detective. Last page.']], else: [
          [LP, 'Detective Marr. Thanks for coming. I\'m on a record — we\'ve got four minutes of Sinatra.'], [LP, 'Three weeks ago a guy starts calling the request line. Always 3 AM. Always the same song. "Moon River."'],
          [LP, 'Always the same dedication. "For Clara, from the lake."'], 'The floor tilts under me. I hold on to the console.',
          [LP, 'Last night he left a message for you. It\'s in the log. I didn\'t want to read it on the air.'], { set: 'lou1' }, { obj: 'Read the request log.' }
        ] }]),
        NOTE(320, 'Request log', 'WGRY REQUEST LOG — NOV. 1989', "11/02  3:10 AM  caller (no name) — 'Moon River' — for Clara, from the lake\n11/09  3:10 AM  same caller — same song — same dedication\n11/16  3:10 AM  same caller — same\n\n11/23  3:10 AM  caller asked for 'the detective'. Said: TELL HIM TO LISTEN AT NINETY-FOUR POINT SEVEN. Hung up. — L.P.", { use: [{ note: "11/02  3:10 AM  caller (no name) — 'Moon River' — for Clara, from the lake\n11/09  3:10 AM  same caller — same song — same dedication\n11/16  3:10 AM  same caller — same\n\n11/23  3:10 AM  caller asked for 'the detective'. Said: TELL HIM TO LISTEN AT NINETY-FOUR POINT SEVEN. Hung up. — L.P.", title: 'WGRY REQUEST LOG' }, { set: 'log' }, { obj: 'Tune the receiver in the transmitter room to 94.7.' }] }),
        DOOR(390, 'trans', 30, 'Transmitter room')
      ]
    },
    trans: {
      name: 'Transmitter room', theme: 'warehouse', w: 340, dark: 0.82,
      props: [{ k: 'pipes', x: 30, n: 3 }, { k: 'bulb', x: 200, y: 44, red: true, r: 50 }],
      objs: [
        DOOR(10, 'studio', 380, 'Studio A'),
        { k: 'console', x: 140, w: 50, label: 'Receiver', use: [{ if: 'log', then: [
          { puzzle: { type: 'tuner', title: 'FIELD RECEIVER', hint: 'He told Lou where to listen.', target: 94.7, message: 'YOU WERE TEN, ELIAS. YOU WERE SUPPOSED TO BE WATCHING HER. WHY DID YOU LET GO OF HER HAND?' }, ok: [
            { sfx: 'stinger' }, { glitch: 1.5 }, 'I tear the headphones off. My hands won\'t stop shaking.', { music: 'musicbox' }, 'Behind me, the door opens.',
            { prop: { id: 'lou2', x: 60 } }, [LP, 'Detective? You look like you\'ve seen a ghost.'], [LP, '...Funny thing. The guy on the phone. His voice.'], [LP, 'Sounded a lot like yours.'], { end: true }
          ] }
        ], else: ['A field receiver. Listening to everything and nothing.'] }] },
        NPC('LOU', 400, '', null, { id: 'lou2', dir: 1 })
      ]
    }
  }
});

// ============================== CHAPTER 7 ==============================
CHAPTERS.push({
  title: 'Cold Storage', music: 'drone',
  intro: [{ shot: 'freezer' }, 'Vance & Sons Meat Packing. Pier 14.', 'Peter Vance hasn\'t been seen in two days. His wife found tape number four in her mailbox. She never played it. She brought it straight to me.', 'I didn\'t play it either. I came here.'],
  start: { room: 'dock', x: 40 }, obj: 'Find Peter Vance.',
  rooms: {
    dock: {
      name: 'Pier 14', theme: 'street', w: 380, rain: true, dark: 0.5,
      props: [{ k: 'car', x: 10, lights: true }, { k: 'fence', x: 120, w: 80 }, { k: 'crate', x: 230, s: 20 }, { k: 'crate', x: 252 }, { k: 'streetlamp', x: 290 }],
      objs: [DOOR(330, 'office', 30, 'Loading door', { facade: 'concrete', fw: 110 })]
    },
    office: {
      name: 'Foreman\'s office', theme: 'warehouse', w: 340, dark: 0.65,
      props: [{ k: 'desk', x: 120, phone: true }, { k: 'cabinet', x: 60 }, { k: 'lamp', x: 180 }, { k: 'poster', x: 240, y: 60 }],
      objs: [
        DOOR(10, 'dock', 320, 'Loading door'),
        NOTE(150, 'Shipping manifest', 'MANIFEST — NOVEMBER', "#4402 — beef sides (40) — Freezer A\n#4419 — pork (22) — Freezer A\n#4436 — poultry (60) — Freezer A\n#4471 — SPECIAL ORDER (1) — Freezer B\n          (signed: P. Vance)", { use: [{ note: "#4402 — beef sides (40) — Freezer A\n#4419 — pork (22) — Freezer A\n#4436 — poultry (60) — Freezer A\n#4471 — SPECIAL ORDER (1) — Freezer B\n          (signed: P. Vance)", title: 'MANIFEST — NOVEMBER' }, 'A special order of one. To freezer B.'] }),
        NOTE(220, 'Note taped to the phone', '', "Freezer B code = the LAST shipment number on the manifest. Stop asking me. — Pete"),
        DOOR(300, 'corridor', 30, 'Cold corridor')
      ]
    },
    corridor: {
      name: 'Cold corridor', theme: 'freezer', w: 380, dark: 0.75,
      props: [{ k: 'flamp', x: 100, flick: true }, { k: 'icicles', x: 0, w: 380 }, { k: 'pipes', x: 160, n: 2 }],
      objs: [
        DOOR(10, 'office', 280, 'Office'),
        { k: 'keypad', x: 300, w: 12, label: 'Freezer B keypad', use: [{ if: 'fb', then: ['Open.'], else: [{ puzzle: { type: 'keypad', title: 'FREEZER B', hint: 'Four digits.', code: '4471' }, ok: [{ set: 'fb' }, 'The seal hisses. Cold pours out over my shoes.'] }] }] },
        DOOR(330, 'freezer', 40, 'Freezer B', { metal: true, lock: 'fb', lockMsg: ['Sealed. Keypad lock.'] })
      ]
    },
    freezer: {
      name: 'Freezer B', theme: 'freezer', w: 360, dark: 0.82, music: 'tension',
      props: [{ k: 'icicles', x: 0, w: 360 }, { k: 'hook', x: 120, frost: true }, { k: 'hook', x: 300, frost: true }, { k: 'writing', x: 150, y: 70, text: 'WE ALL LIED' }, { k: 'bulb', x: 200, y: 40, r: 50 }],
      objs: [
        { k: 'door', x: 14, w: 22, metal: true, label: 'Freezer door', use: [{ if: 'freed', then: [{ goto: 'corridor', x: 300 }], else: [{ if: 'trapped', then: ['Locked from the outside. I pound on it until my fists bleed.'], else: [{ goto: 'corridor', x: 300 }] }] }] },
        { x: 190, w: 30, k: 'body', uncovered: true, coat: '#6a7a8a', label: 'Peter Vance', use: ['Peter Vance. Frozen against the wall, curled up, fingernails torn off.', 'He spent his last hours scratching three words into the frost above him: WE ALL LIED.'] },
        { k: 'item', x: 260, w: 10, c: '#ddd', label: 'Something in his hand', once: true, use: [
          IT('polaroid2', 'Polaroid: six counselors', 'Six young counselors on a dock, summer 1971. Kessler, Crane and Vance circled in red. A woman with dark curls. A thin man with glasses. The sixth face is scratched out with a needle.'),
          'A Polaroid. Six counselors on the Lake Wren dock, summer 1971.', 'Three faces circled in red: Kessler. Crane. Vance. The sixth face has been scratched away.',
          { sfx: 'door' }, { shake: 0.6 }, 'BANG. The freezer door slams. A bolt slides home on the other side.', { sfx: 'hum' }, 'The cooling fans roar to life. Frost begins to climb my sleeves.',
          { set: 'trapped' }, { obj: 'Find a way out before you freeze.' }
        ] },
        { k: 'switchbox', x: 70, w: 20, if: 'trapped', label: 'Emergency release', use: [{ if: 'freed', then: ['Already open.'], else: [{ puzzle: { type: 'switches', mode: 'lights', title: 'EMERGENCY RELEASE', hint: 'Every relay must be lit. Each one throws its neighbours.', n: 4, init: [0, 1, 0, 0], time: 45, okMsg: 'DOOR RELEASED' }, ok: [
          { set: 'freed' }, { music: 'drone' }, 'The bolt shoots back. I fall out into the corridor, my breath tearing at my throat.',
          'Taped to the outside of the door, where I couldn\'t miss it: tape number four.',
          TAPE('NO. 004 — P. VANCE', "Peter kept meat cold for twenty years. His heart, colder.\n\nHe begged. He offered money. He said it was Victor's idea, it was all Victor's idea. They always blame someone.\n\nI left you the photograph so you could see our faces. Count them, Elias. Five counselors.\n\nAnd the one who held the camera."),
          [E, '"Victor\'s idea."'], { glitch: 0.8 }, 'The name slides off my mind like water off glass. I can\'t hold it. Why can\'t I hold it?', { end: true }
        ] , timeout: [{ die: 'FROZEN SOLID' }] }] }] }
      ]
    }
  }
});

// ============================== CHAPTER 8 ==============================
CHAPTERS.push({
  title: 'Lake Wren', music: 'memory',
  intro: [{ shot: 'lake' }, 'I haven\'t been to Lake Wren in eighteen years. Dr. Halloway told me never to go back.', 'He said the lake was "a wound, not a place." I drove here anyway. It took fifty minutes. It took eighteen years.'],
  start: { room: 'trail', x: 50 }, obj: 'Explore the abandoned camp.',
  rooms: {
    trail: {
      name: 'Camp Wren trailhead', theme: 'forest', w: 420, dark: 0.55, fog: true, music: 'drone',
      props: [{ k: 'car', x: 10, lights: true }, { k: 'tree', x: 200 }, { k: 'tree', x: 290 }],
      objs: [
        { x: 140, w: 20, k: 'poster', y: 92, c: '#4a3a2a', label: 'Sign', use: ['CAMP WREN — CLOSED BY ORDER OF THE COUNTY, 1972.', 'Underneath, someone has carved: SHE IS STILL IN THE WATER.'] },
        PATH(390, 'camp', 30)
      ]
    },
    camp: {
      name: 'The cabins', theme: 'forest', w: 640, dark: 0.6, fog: true,
      props: [{ k: 'cabin', x: 50 }, { k: 'cabin', x: 170 }, { k: 'cabin', x: 290, lit: true }, { k: 'cabin', x: 410 }],
      objs: [
        PATH(10, 'trail', 380, 'Back to the car'),
        { x: 58, w: 20, label: 'Cabin door', use: ['A faded painting of a BEAR on the door.', 'Bear cabin. My cabin. I slept in the top bunk.'] },
        { x: 178, w: 20, label: 'Cabin door', use: ['An OWL painted on this door. One eye has been scratched out.'] },
        { x: 298, w: 20, label: 'Cabin door', use: ['A FOX. There\'s a light on inside. There can\'t be a light on inside.', 'I look in the window. Bunks. Dust. Nobody.'] },
        { x: 418, w: 20, label: 'Cabin door', use: ['A DEER, drinking. The girls\' cabin. Clara\'s cabin.'] },
        NOTE(500, 'Paper nailed to a tree', 'CAMP SONG', "(in a child's careful handwriting)\n\nThe Bear goes to sleep first,\nthe Owl keeps the watch,\nthe Fox runs at midnight,\nthe Deer drinks at dawn.\n\nAnd nobody, nobody, nobody goes out on the water."),
        DOOR(550, 'mess', 30, 'Mess hall'),
        PATH(610, 'boathouse', 30, 'Path to the boathouse')
      ]
    },
    mess: {
      name: 'Mess hall', theme: 'warehouse', w: 360, dark: 0.82,
      props: [{ k: 'table', x: 70, w: 50 }, { k: 'table', x: 200, w: 50 }, { k: 'bulb', x: 150, y: 50, off: true }, { k: 'window', x: 290, y: 40, city: false }],
      objs: [
        DOOR(10, 'camp', 540, 'Outside'),
        NOTE(140, 'Counselor roster', 'COUNSELOR ROSTER — SUMMER 1971', "M. KESSLER — waterfront\nJ. CRANE — music\nP. VANCE — kitchen\nA. MORENO — arts & crafts\nH. OSTROW — film nights\n\nHEAD COUNSELOR: V. H", { use: [{ note: "M. KESSLER — waterfront\nJ. CRANE — music\nP. VANCE — kitchen\nA. MORENO — arts & crafts\nH. OSTROW — film nights\n\nHEAD COUNSELOR: V. H________ (the rest is torn away)", title: 'COUNSELOR ROSTER — SUMMER 1971' }, 'Moreno and Ostrow. Two names still alive. Maybe.', 'And the head counselor. V. H. The page is torn right through the name.', { glitch: 0.5 }, 'I have a feeling I should know it. The feeling passes.'] }),
        NOTE(250, 'Incident report (carbon copy)', 'COUNTY SHERIFF — INCIDENT REPORT', "July 19, 1971, approx. 11 PM.\n\nCamper CLARA MARR (age 7) drowned off the main dock.\n\nPer statements of five (5) counselors, the deceased's brother ELIAS MARR (age 10) took her to the dock after lights-out against camp rules, and let go of her hand.\n\nAll five statements are in agreement. No charges.", { use: [{ note: "July 19, 1971, approx. 11 PM.\n\nCamper CLARA MARR (age 7) drowned off the main dock.\n\nPer statements of five (5) counselors, the deceased's brother ELIAS MARR (age 10) took her to the dock after lights-out against camp rules, and let go of her hand.\n\nAll five statements are in agreement. No charges.", title: 'INCIDENT REPORT' }, 'Five statements. Word for word. Like a song they all learned.'] })
      ]
    },
    boathouse: {
      name: 'Boathouse', theme: 'lake', w: 420, dark: 0.6, fog: true,
      props: [{ k: 'dock', x: 220, w: 200, y: 148, water: true }, { k: 'boat', x: 330, y: 158 }],
      objs: [
        PATH(10, 'camp', 590, 'Back to the cabins'),
        PATH(180, 'shore', 40, 'Lakeshore path'),
        { k: 'door', x: 120, w: 22, label: 'Boathouse padlock', use: [{ if: 'bh', then: [{ goto: 'bhin', x: 40 }], else: [{ puzzle: { type: 'sequence', title: 'PADLOCK', hint: 'A brass lock with six animal tumblers. Camp kids made it.', symbols: ['BEAR', 'WOLF', 'OWL', 'HAWK', 'FOX', 'DEER'], answer: [0, 2, 4, 5], wrongMsg: 'IT STAYS SHUT' }, ok: [{ set: 'bh' }, 'The padlock falls into the mud.', { goto: 'bhin', x: 40 }] }] }] }
      ]
    },
    shore: {
      name: 'The main dock', theme: 'lakeside', w: 600, dark: 0.42, rain: true, music: 'memory', shore: 330,
      props: [{ k: 'moonglow', x: 0 }, { k: 'signpost', x: 112 }, { k: 'bench', x: 200 }, { k: 'dock', x: 330, w: 270, y: 148 }, { k: 'boat', x: 400, y: 160 }, { k: 'lantern', x: 572, y: 122 }],
      objs: [
        PATH(10, 'boathouse', 180, 'Back to the boathouse'),
        { x: 108, w: 30, label: 'Sign', use: ['MAIN DOCK — NO SWIMMING AFTER DARK. LIFEGUARD ON DUTY 9 TO 5.', 'Someone has scratched out DARK and carved MOON above it. A child\'s letters. Deep ones.'] },
        { x: 200, w: 34, label: 'Bench', use: ['A bench facing the water. The counselors sat here with their bottle in a paper bag.', 'The slats are soft with rot. The rain beads on them like sweat.'] },
        { x: 290, w: 24, label: 'Cattails', use: ['Cattails, as tall as a seven-year-old. They hiss against each other when the wind turns.', 'For a second it sounds like somebody whispering my name. My old name. Eli.'] },
        { x: 520, w: 36, label: 'End of the dock', use: [
          'The end of the main dock. Where the sheriff\'s report says I was standing.', 'Half a moon tonight. Half in the sky, half in the water. The rain keeps breaking the lower half apart and putting it back together.',
          'Clara wanted to see the moon on the water. This is what she saw. This is the last thing she saw.',
          { if: 'shore', then: ['The water is very still between the raindrops. I don\'t look down for long.'], else: [{ sfx: 'splash' }, { shake: 0.3 }, 'Something breaks the surface under the boards—', '...a fish. Only a fish. My heart doesn\'t believe it.', { set: 'shore' }] }
        ] }
      ]
    },
    bhin: {
      name: 'Inside the boathouse', theme: 'warehouse', w: 320, dark: 0.86, music: 'memory',
      props: [{ k: 'boat', x: 100 }, { k: 'pipes', x: 260, n: 1 }],
      objs: [
        DOOR(10, 'boathouse', 140, 'Outside'),
        { k: 'ribbon', x: 170, w: 10, label: 'A red ribbon', once: true, use: [
          'A red ribbon, nailed to the wall. Eighteen years and it hasn\'t faded.', { shot: 'lake_1971' }, { music: 'memory' },
          'And I remember. Not the dock. The bonfire. The counselors laughing, drinking from a bottle in a paper bag.', 'Clara wanted to see the moon on the water. A grown-up said he would take her. In the boat.',
          'I was asleep in the Bear cabin. Bear goes to sleep first.', { shot: null }, { set: 'ribbon' }, { prop: { id: 'ghost', x: 260 } }, { sfx: 'stinger' }
        ] },
        NPC('CLARA', 999, 'Clara', [[CL, 'You weren\'t on the dock, Eli.'], [CL, 'You were asleep. You always fall asleep first.'], [CL, 'Somebody else took me to see the moon.'], [E, 'Who? Clara, who?'], [CL, 'Ask the man who makes you count.'], { lightning: true }, { prop: { id: 'ghost', x: 999 } }, 'Lightning. And she is gone.', { fade: 'out', dur: 2 }, { end: true }], { id: 'ghost', dir: -1 })
      ]
    }
  }
});

// ============================== CHAPTER 9 ==============================
CHAPTERS.push({
  title: 'Missing Time', music: 'tension',
  intro: [{ shot: 'mud_hands' }, 'I wake up in my car at 4:40 in the morning. Parked outside my building.', 'The engine is cold. There is mud under my fingernails. Lake mud.', 'I don\'t remember driving back from Lake Wren. I don\'t remember the last six hours.'],
  start: { room: 'hall', x: 40 }, obj: 'Get to your apartment.',
  rooms: {
    hall: {
      name: 'Fourth floor hallway', theme: 'apartment', w: 420, dark: 0.78,
      props: [{ k: 'bulb', x: 110, y: 46, flick: true }, { k: 'bulb', x: 300, y: 50, if: 'L2' }],
      objs: [
        DOOR(10, 'hall', 40, 'Stairwell', { lock: 'never', lockMsg: ['My apartment is down the hall. Not that way.'] }),
        { k: 'frame', x: 150, y: 58, c: '#0a0a0a', w: 22, ifnot: 'L1', label: 'A picture frame, turned around', use: ['A frame hanging backwards on the wall. I turn it over.', 'It\'s Clara\'s photograph. My photograph. From my apartment.', 'I turned it to the wall. I remember my own hand doing it. I don\'t remember when.', { set: 'L1' }, { glitch: 0.6 }] },
        { k: 'tv', x: 210, w: 22, on: true, eye: true, if: 'L1', ifnot: 'L2', label: 'Television', use: ['There is no television in this hallway. There is now.', 'On the screen: this hallway. A man in a coat stands where I stand.', 'He turns and looks at the camera. He has my face. He is smiling. I am not smiling.', { set: 'L2' }, { sfx: 'stinger' }, { glitch: 1 }] },
        { k: 'cassette', x: 280, w: 14, if: 'L2', ifnot: 'L3', label: 'A pile of cassettes', use: ['Cassettes. Dozens. The labels are in my handwriting.', 'ELIAS — 1972. ELIAS — 1973. ELIAS — 1974. One for every year.', 'I don\'t remember writing them. I don\'t remember any of this.', { set: 'L3' }, { glitch: 0.6 }] },
        DOOR(380, 'hall', 40, 'Apartment 4C', { ifnot: 'L3', use: [{ glitch: 0.6 }] }),
        DOOR(380, 'apt', 40, 'Apartment 4C', { if: 'L3' })
      ],
      trig: [
        { x: 60, w: 10, if: 'L1', ifnot: 'L2', run: ['...The same hallway. The bulb buzzing in the same place.', 'I just walked through that door.'] },
        { x: 60, w: 10, if: 'L2', ifnot: 'L3', run: ['Again. Something is different. Something is always different.'] },
        { x: 60, w: 10, if: 'L3', run: ['The hallway is quiet now. Like it\'s waiting to see what I\'ll do.'] },
        { x: 360, w: 10, ifnot: 'L1', run: ['Something here is wrong. Something I should look at.'] }
      ]
    },
    apt: {
      name: "Elias's apartment", theme: 'apartment', w: 400, dark: 0.8,
      props: [{ k: 'window', x: 50, curtain: true }, { k: 'sofa', x: 100 }, { k: 'tv', x: 180, on: true }, { k: 'desk', x: 230, phone: true }],
      objs: [
        HIDE(320, 'Closet'),
        { x: 350, w: 20, label: 'Closet shelf', once: true, use: [
          'On the top shelf of my closet, behind the shoe box, where I keep things I don\'t want to see:', 'A cassette I have never seen before.',
          IT('tape005', 'Cassette No. 005', "'NO. 005 — A. MORENO (PENDING).' Found in my own closet."),
          { shot: 'tape_closeup', label: 'NO. 005 — PENDING' }, '"Pending." She\'s still alive. Ada Moreno is still alive.', { shot: null },
          { sfx: 'phone' }, { wait: 1.2 }, { sfx: 'phone' }, { obj: 'Answer the phone.' }, { set: 'ring' }
        ] },
        { x: 254, w: 16, if: 'ring', label: 'Phone', use: [
          [RY, 'Eli, where have you been? I\'ve been calling since midnight.'], [E, 'Driving.'], [RY, 'We picked up Lou Penner. Voice analysis on the request-line calls matches him. Close enough for the Captain.'],
          [RY, 'And he knew things, Eli. About the lake. Get down here.'], 'I look at the cassette in my hand. I put it in my coat pocket.', 'I don\'t tell her.', { end: true }
        ] }
      ]
    }
  }
});

// ============================== CHAPTER 10 ==============================
CHAPTERS.push({
  title: 'Requests', music: 'drone',
  intro: [{ shot: 'interrogation' }, 'Interrogation Room B. 11:20 PM.', 'Lou Penner has been sitting under that bulb for six hours. He hasn\'t asked for a lawyer. He keeps asking for me.'],
  start: { room: 'observe', x: 60 }, obj: 'Talk to the Captain, then question Lou Penner.',
  rooms: {
    observe: {
      name: 'Observation room', theme: 'office', w: 360, dark: 0.55,
      props: [{ k: 'window', x: 220, y: 40, w: 60, h: 40, city: false }, { k: 'flamp', x: 140 }, { k: 'clock', x: 30 }],
      objs: [
        NPC('CAPTAIN', 120, 'Captain Hollis', [[CP, 'Penner\'s got no alibi for any of the three nights. He worked as a projectionist\'s assistant in \'71. Up near Lake Wren.'], [CP, 'He knew about your sister. He knew about the ribbon.'], [CP, 'Go on, Marr. He won\'t talk to anyone but you. Then I want you to go home and stay there.']], { dir: 1 }),
        NPC('REYES', 180, 'Reyes', [[RY, 'I don\'t like it, Eli. The voice match is "close." He\'s a radio man. Half the city knows his voice.'], [RY, 'If it\'s not him, the clock is still running for Ada Moreno. Wherever she is.']]),
        DOOR(320, 'interro', 30, 'Interrogation room')
      ]
    },
    interro: {
      name: 'Interrogation room B', theme: 'office', w: 320, dark: 0.65,
      props: [{ k: 'bulb', x: 170, y: 50, swing: 3 }, { k: 'table', x: 140, w: 60 }, { k: 'clock', x: 280 }],
      objs: [
        DOOR(10, 'observe', 300, 'Observation'),
        NPC('LOU', 200, 'Lou Penner', [{ if: 'lou', then: [[LP, 'Ninety-nine and one, Detective. At midnight.']], else: [
          [LP, 'Detective. Good. Tell them. Tell them I play records.'], [E, 'You knew about the ribbon, Lou.'], [LP, 'Because he told me! On the phone. He talks, I listen. That\'s my whole job.'],
          [LP, 'Every request came with numbers. Frequencies. The last one — he said "Ninety-nine point one, at midnight. For the wrong man."'],
          [LP, 'I didn\'t understand it then. I do now.'], 'I look at the clock. 11:52.', { set: 'lou' }, { obj: 'Tune the police scanner to 99.1.' }
        ] }]),
        { k: 'radio', x: 60, w: 20, label: 'Police scanner', use: [{ if: 'lou', then: [{ puzzle: { type: 'tuner', title: 'POLICE SCANNER', hint: 'Midnight. Ninety-nine and one.', target: 99.1, message: 'THE WRONG MAN SITS IN YOUR CHAIR. THE FAIRGROUND IS CLOSED FOR THE SEASON. ADA IS SPINNING. MIDNIGHT.' }, ok: [
          { sfx: 'stinger' }, [E, 'It\'s not him. He\'s in this room. It\'s not him.'], [LP, 'I told you!'], { shot: 'carousel' }, 'The Greywater Fairground. Closed since Labor Day.', 'I am in my car before the Captain can stop me. It\'s eight minutes to midnight.', { end: true }
        ] }], else: ['A scanner. Somebody left it on in here.'] }] }
      ]
    }
  }
});
