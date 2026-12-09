// DEAD AIR — story, chapters 11-20.
Art.OSTROW = { coat: '#3a3a2a', coat2: '#2a2a1e', hair: '#6a6a60', glasses: true, skin: '#c0a088', long: false };
Art.ADA = { coat: '#5a2a3a', coat2: '#401e2a', female: true, hair: '#2a1a10', skin: '#b89070', long: false };

// ============================== CHAPTER 11 ==============================
CHAPTERS.push({
  title: 'The Carousel', music: 'musicbox',
  intro: [{ shot: 'carousel' }, '11:58 PM. The Greywater Fairground.', 'The lights are on. All of them. The calliope is playing. The fairground has no power.'],
  start: { room: 'gate', x: 40 }, obj: 'Find Ada Moreno.',
  rooms: {
    gate: {
      name: 'Fairground gate', theme: 'fair', w: 380, dark: 0.5,
      props: [{ k: 'fence', x: 0, w: 120 }, { k: 'booth', x: 160 }, { k: 'streetlamp', x: 240, flick: true }],
      objs: [{ x: 166, w: 20, label: 'Ticket booth', use: ['A sign in the window: CLOSED FOR THE SEASON. SEE YOU IN SPRING!', 'Underneath, in red: ONE MORE RIDE.'] }, PATH(340, 'midway', 30, 'Enter the fairground')]
    },
    midway: {
      name: 'The midway', theme: 'fair', w: 520, dark: 0.55,
      props: [{ k: 'streetlamp', x: 120, flick: true }, { k: 'streetlamp', x: 380 }, { k: 'crate', x: 200 }, { k: 'barrel', x: 330 }],
      objs: [
        PATH(10, 'gate', 330, 'Back to the gate'),
        DOOR(40, 'mirror', 40, 'Hall of Mirrors', { lock: 'chase2', lockMsg: ['The Hall of Mirrors. Chained shut.'] }),
        NOTE(150, 'Maintenance tag', 'CAROUSEL — MAINT. TAG', "EMERGENCY STOP is in the control shack.\n\nAll relays must be LIT to cut the motor. Each relay you throw also throws the ones beside it. Don't ask me, I didn't wire it.\n\n— Gus"),
        DOOR(260, 'shack', 30, 'Control shack', { facade: 'wood', fw: 60 }),
        PATH(490, 'carousel', 30, 'Toward the music')
      ],
      trig: [{ x: 100, w: 300, if: 'ada_talk', ifnot: 'chase2', run: [{ sfx: 'stinger' }, { set: 'chase2' }, 'He\'s here. Between me and the gate.', { obj: 'Get into the Hall of Mirrors!' }, { chase: { x: 600, speed: 50 } }] }]
    },
    carousel: {
      name: 'The carousel', theme: 'fair', w: 380, dark: 0.45,
      props: [{ k: 'carousel', id: 'car', x: 160, spd: 3, victim: true }],
      objs: [
        PATH(10, 'midway', 480, 'Back to the midway'),
        NPC('ADA', 120, 'Ada Moreno', [{ if: 'ada_talk', then: ['She\'s gone.'], else: [
          { if: 'ada_dead', then: ['Ada Moreno is lying where the horses threw her. The motor burned out too late.', 'She isn\'t breathing.', 'In her fist: a cassette. Number five. The one I found in my own closet is in my pocket. This one is identical.'], else: [
            [AD, 'You... the boy. You\'re the boy.'], [E, 'Don\'t talk. The ambulance is coming.'], [AD, 'You were asleep. In the cabin. We knew... we always knew.'],
            [AD, 'He told us what to say. He said it was kinder... a child\'s mistake... nobody punishes a child...'], [E, 'Who? Who told you?'],
            [AD, 'Victor.'], { glitch: 1.2 }, { sfx: 'static' }, 'The name hits me and slides away. Like a hand pulling back from a stove.', [E, 'Victor who?'],
            'But Ada Moreno doesn\'t answer anymore.'
          ] },
          { set: 'ada_talk' }, { music: 'tension' }, { obj: 'Get out of the fairground.' }
        ] }], { if: 'stopped', lying: true }),
        { x: 200, w: 40, ifnot: 'stopped', label: 'The carousel', use: ['Ada Moreno is strapped to a painted horse. The carousel spins faster than it was ever built to.', 'I try to grab a pole. It nearly takes my arm off.', { obj: 'Stop the carousel. Find the control shack.' }] }
      ],
      first: [{ music: 'musicbox' }, 'Ada Moreno. Strapped to the horses with leather belts. Every turn her head snaps back.', 'Her mouth is open. If she is screaming, the calliope drowns it.', { set: 'seen' }, { obj: 'Stop the carousel. Find the control shack.' }]
    },
    shack: {
      name: 'Control shack', theme: 'warehouse', w: 320, dark: 0.7,
      props: [{ k: 'bulb', x: 160, y: 40, flick: true }, { k: 'pipes', x: 40, n: 2 }],
      objs: [
        DOOR(10, 'midway', 250, 'Midway'),
        { k: 'switchbox', x: 150, w: 20, label: 'Relay panel', use: [{ if: 'stopped', then: ['Silence.'], else: [{ if: 'seen', then: [{ puzzle: { type: 'switches', mode: 'lights', title: 'CAROUSEL RELAYS', hint: 'Light every relay. Each one throws its neighbours. Hurry.', n: 6, init: [0, 1, 1, 0, 0, 1], time: 45, okMsg: 'MOTOR CUT' }, ok: [{ set: 'stopped' }, { prop: { id: 'car', spd: 0 } }, { music: 'drone' }, 'The motor dies with a long, falling groan. The calliope slurs and stops.', { obj: 'Get to Ada.' }], timeout: [{ set: ['stopped', 'ada_dead'] }, { prop: { id: 'car', spd: 0 } }, { sfx: 'metal' }, 'Something in the motor screams and seizes. Smoke. Silence.', 'Too slow. I was too slow.', { obj: 'Get to Ada.' }] }], else: ['A relay panel. What does it run?'] }] }] }
      ]
    },
    mirror: {
      name: 'Hall of Mirrors', theme: 'mirror', w: 320, dark: 0.8,
      first: ['I pull the door shut behind me. Hundreds of me pull hundreds of doors.', { end: true }]
    }
  }
});

// ============================== CHAPTER 12 ==============================
CHAPTERS.push({
  title: 'Mirror House', music: 'drone',
  intro: [{ shot: 'mirror_face' }, 'He didn\'t follow me in. I don\'t think he needed to.', 'In the Hall of Mirrors, every reflection is a little bit late.'],
  start: { room: 'm1', x: 40 }, obj: 'Find a way out of the Hall of Mirrors.',
  rooms: {
    m1: {
      name: 'Hall of Mirrors', theme: 'mirror', w: 420, dark: 0.75,
      props: [{ k: 'mirror', x: 70 }, { k: 'mirror', x: 130 }, { k: 'mirror', x: 250 }, { k: 'mirror', x: 310 }, { k: 'bulb', x: 210, y: 40, r: 50, flick: true }],
      objs: [
        { k: 'mirror', x: 190, w: 20, label: 'Mirror', use: ['Written on the glass, from the other side: YOU WERE THERE.', 'I wipe it. It\'s on the other side. It\'s on the other side.'] },
        DOOR(390, 'm2', 40, 'Narrow passage')
      ]
    },
    m2: {
      name: 'Hall of Mirrors', theme: 'mirror', w: 480, dark: 0.8,
      props: [{ k: 'mirror', x: 60 }, { k: 'mirror', x: 120 }, { k: 'mirror', x: 300 }, { k: 'mirror', x: 360 }],
      objs: [
        DOOR(10, 'm1', 380, 'Back'),
        { k: 'mirror', x: 200, w: 20, crack: true, label: 'Mirror with writing', use: ['Scrawled across the glass in something red: 1791', 'In the mirror, my reflection\'s lips are moving. Two words, over and over.', 'He\'s saying: "Backwards. Backwards."'] },
        { k: 'keypad', x: 410, w: 12, label: 'Keypad on the exit', use: [{ if: 'm2', then: ['Open.'], else: [{ puzzle: { type: 'keypad', title: 'EXIT', hint: 'Somebody installed a police-grade lock in a funhouse.', code: '1971' }, ok: [{ set: 'm2' }, 'Nineteen seventy-one. Of course it is.'] }] }] },
        DOOR(440, 'm3', 40, 'Exit', { lock: 'm2', lockMsg: ['Locked. A keypad beside it.'] })
      ]
    },
    m3: {
      name: 'The last mirror', theme: 'mirror', w: 360, dark: 0.7, music: 'musicbox',
      props: [{ k: 'mirror', x: 70 }, { k: 'mirror', x: 290 }],
      objs: [{ k: 'mirror', x: 170, w: 20, wrong: true, id: 'wm', label: 'Your reflection', once: true, use: [
        'My reflection doesn\'t move when I move. It\'s looking at me.', [RF, 'You\'ve been asleep for eighteen years, Eli.'], [RF, 'Every Thursday he puts you back to sleep.'],
        [E, 'Who?'], [RF, 'You know who. You just can\'t keep it. He made sure of that.'], [RF, 'Ask the doctor what he made you forget. Ask him who held the camera.'],
        { prop: { id: 'wm', crack: true } }, { sfx: 'stinger' }, { glitch: 2 }, { shake: 0.8 }, 'The glass cracks from the inside.', { fade: 'out', dur: 2 },
        'The floor comes up to meet me.', { end: true }
      ] }]
    }
  }
});

// ============================== CHAPTER 13 ==============================
CHAPTERS.push({
  title: 'Internal Affairs', music: 'drone',
  intro: [{ shot: 'precinct' }, 'They found me on the floor of the Hall of Mirrors at 2 AM. And they found cassette number five in my coat.', [CP, 'Your prints are on it, Marr. Only yours. The Moreno tape.'], [CP, 'Badge. Gun. You\'re suspended pending review. Go home before I have to arrest you.'], { shot: 'black' }, 'At 3 AM, I go back. The back way.'],
  start: { room: 'alley', x: 40 }, obj: 'Get into the evidence room unseen.',
  rooms: {
    alley: {
      name: 'Precinct 9 — back alley', theme: 'street', w: 400, rain: true, dark: 0.55,
      props: [{ k: 'crate', x: 100, s: 20 }, { k: 'barrel', x: 130 }, { k: 'streetlamp', x: 250, flick: true }],
      objs: [
        NOTE(200, 'Note under a brick', 'FOLDED NOTE', "Eli —\n\nThey changed the evidence room code after you got pulled. It's your sister's birthday. Hollis picked it. I don't know why. I don't like it.\n\nNight guard walks the 2nd floor hall with a flashlight. The old lockers have no locks — you can hide in them.\n\nBurn this.\n— D.", { use: [{ note: "Eli —\n\nThey changed the evidence room code after you got pulled. It's your sister's birthday. Hollis picked it. I don't know why. I don't like it.\n\nNight guard walks the 2nd floor hall with a flashlight. The old lockers have no locks — you can hide in them.\n\nBurn this.\n— D.", title: 'FOLDED NOTE' }, 'Clara\'s birthday. The second of June. Oh-six, oh-two.'] }),
        DOOR(360, 'hall2', 30, 'Back door')
      ]
    },
    hall2: {
      name: '2nd floor hallway', theme: 'office', w: 600, dark: 0.85,
      props: [{ k: 'flamp', x: 300, off: true }, { k: 'window', x: 100, y: 40, w: 30, h: 36 }],
      objs: [
        DOOR(10, 'alley', 340, 'Back stairs'),
        HIDE(190, 'Locker'), HIDE(330, 'Locker'), HIDE(470, 'Locker'),
        { k: 'keypad', x: 540, w: 12, label: 'Evidence room keypad', use: [{ if: 'ev2', then: ['Open.'], else: [{ puzzle: { type: 'keypad', title: 'EVIDENCE ROOM', hint: 'Her birthday. MMDD.', code: '0602' }, ok: [{ set: 'ev2' }] }] }] },
        DOOR(566, 'ev', 40, 'Evidence room', { metal: true, lock: 'ev2', lockMsg: ['Locked.'] })
      ],
      first: [{ killer: { guard: true, mode: 'patrol', x: 400, a: 150, b: 540, speed: 26, sight: 70, dir: -1 } }, 'A flashlight beam sweeps the hall. The night guard.', 'If his light finds me, it\'s over. Lockers. Timing.']
    },
    ev: {
      name: 'Evidence room', theme: 'warehouse', w: 320, dark: 0.7,
      props: [{ k: 'shelf', x: 60 }, { k: 'shelf', x: 100 }, { k: 'bulb', x: 200, y: 40 }],
      objs: [
        { k: 'cabinet', x: 200, w: 18, label: 'Archivist case files', once: true, use: [
          { note: "LAB REPORT — Tapes 001 to 005\n\nAll originals recorded on a TEAC A-3340 reel-to-reel deck, then dubbed to cassette.\n\nThe deck's hum signature matches serial #A33-0712. Distributor records: SOLD 1970 TO GREYWATER STATE PSYCHIATRIC HOSPITAL, WARD C.", title: 'LAB REPORT' },
          { note: "MARR, ELIAS — PERSONNEL\n\nConfidential psychiatric referral (1972), sealed. Note clipped to front:\n\n'Prior treatment records: see Ward C archive, Greywater State.'", title: 'PERSONNEL FILE' },
          'Ward C. The children\'s ward.', 'I\'ve been there. I was eleven. I remember the green walls and a man who made me count.', { end: true }
        ] }
      ]
    }
  }
});

// ============================== CHAPTER 14 ==============================
CHAPTERS.push({
  title: 'Ward C', music: 'tension',
  intro: [{ shot: 'asylum' }, 'Greywater State Psychiatric Hospital. Closed 1980.', 'They say the patients were moved. They say a lot of things.'],
  start: { room: 'grounds', x: 40 }, obj: 'Find the Ward C records.',
  rooms: {
    grounds: {
      name: 'Hospital grounds', theme: 'forest', w: 400, dark: 0.6, fog: true,
      props: [{ k: 'fence', x: 0, w: 140 }, { k: 'tree', x: 200 }],
      objs: [{ x: 160, w: 20, k: 'poster', y: 92, c: '#3a3a30', label: 'Sign', use: ['GREYWATER STATE PSYCHIATRIC HOSPITAL. "Rest. Recover. Remember."'] }, DOOR(360, 'lobby', 30, 'Main entrance', { facade: 'concrete', fw: 120 })]
    },
    lobby: {
      name: 'Lobby', theme: 'asylum', w: 400, dark: 0.8,
      props: [{ k: 'wheelchair', x: 100 }, { k: 'desk', x: 180, papers: true }, { k: 'flamp', x: 220, green: true, flick: true }],
      objs: [
        DOOR(10, 'grounds', 340, 'Outside', { use: [{ if: 'file', then: [{ shot: 'asylum' }, 'I sit in the car with the file on my knees until the sun comes up.', 'Seventeen years. Every Thursday.', { end: true }], else: [] }] }),
        NOTE(140, 'Directory', 'DIRECTORY', "WARD A — Adult (closed)\nWARD B — Long-term (closed)\nWARD C — Children's Program  →\n\nRECORDS: end of Ward C"),
        DOOR(370, 'wardc', 30, 'Ward C')
      ]
    },
    wardc: {
      name: 'Ward C', theme: 'asylum', w: 640, dark: 0.88,
      props: [{ k: 'flamp', x: 120, green: true, flick: true }, { k: 'flamp', x: 420, green: true, flick: true }, { k: 'hbed', x: 60, strap: true }, { k: 'hbed', x: 260, strap: true, stain: true }, { k: 'hbed', x: 520, strap: true }, { k: 'writing', x: 340, y: 72, text: 'COUNT BACKWARDS' }],
      objs: [
        DOOR(10, 'lobby', 360, 'Lobby'),
        HIDE(200, 'Linen closet'), HIDE(460, 'Linen closet'),
        { x: 280, w: 30, label: 'Bed tag', use: ['A paper tag wired to the bed frame, brittle as a leaf.', 'PATIENT 7 - 21 - 3. MARR, E. AGE 11.', 'This was my bed.'] },
        { k: 'hbed', x: 520, w: 46, label: 'Bed', use: ['Leather straps. Child-sized.'] },
        DOOR(600, 'records', 30, 'Records')
      ],
      trig: [{ x: 300, w: 300, if: 'file', run: [{ killer: { x: -30, mode: 'stand', dir: 1 } }, { sfx: 'stinger' }, 'The lobby door. Someone just came through it.', { obj: 'HIDE in a linen closet. Let him pass.' }, { chase: { x: -30, speed: 40 } }, 'He walks past. Right past. I can hear him breathing through the mask.', 'Then the records door slams, and he is gone.', { obj: 'Get out of the hospital.' }] }]
    },
    records: {
      name: 'Records room', theme: 'archive', w: 340, dark: 0.85,
      props: [{ k: 'cabinet', x: 60 }, { k: 'cabinet', x: 80 }, { k: 'cabinet', x: 100 }, { k: 'bulb', x: 200, y: 44, flick: true }],
      objs: [
        DOOR(10, 'wardc', 590, 'Ward C'),
        { k: 'cabinet', x: 240, w: 18, label: 'Locked file cabinet', use: [{ if: 'file', then: ['Empty now.'], else: [{ puzzle: { type: 'dial', title: 'FILE CABINET', hint: 'Patients were filed by number.', combo: [7, 21, 3], max: 40 }, ok: [
          { set: 'file' }, IT('file', 'Patient file: MARR, E.', 'Ward C, 1972. Attending: Dr. V. Halloway. "Subject is highly suggestible. Subject must never revisit the lake."'),
          { note: "PATIENT: MARR, ELIAS. Admitted Sept. 1972, age 11.\nAttending: Dr. V. HALLOWAY (resident)\n\nSubject presents with survivor guilt, nightmares, and conflicting memories of the night of 7/19/71 (claims he was asleep).\n\nSubject is HIGHLY SUGGESTIBLE. Through hypnotic regression we have successfully consolidated the narrative: he held her hand on the dock, and he let go.\n\nSubject must never revisit the lake.\n— V.H.", title: 'WARD C — PATIENT FILE' },
          [E, 'Halloway. My Halloway.'], 'Seventeen years. Every Thursday. He has been my doctor since the day I was admitted.',
          'V.H. Victor Halloway. Head counselor V. H——.', { glitch: 1.5 }, { sfx: 'static' }, '...The thought is there and then it isn\'t. Like a station drifting.', 'What was I thinking about?',
          { obj: 'Get out of the hospital.' }
        ] }] }] }
      ]
    }
  }
});

// ============================== CHAPTER 15 ==============================
var CHAPTER_15 = {
  title: 'The Projectionist', music: 'tension',
  intro: [{ shot: 'cinema_fire' }, 'The Rialto Picture House. Closed since 1984.', 'Henry Ostrow ran the film nights at Camp Wren. He still owns the Rialto. It is on fire.'],
  start: { room: 'lobby', x: 40 }, obj: 'Find Henry Ostrow.',
  rooms: {
    lobby: {
      name: 'Rialto lobby', theme: 'cinema', w: 400, dark: 0.6,
      props: [{ k: 'poster', x: 70, y: 56, c: '#6a2a20' }, { k: 'poster', x: 100, y: 56, c: '#3a3a6a' }, { k: 'smoke', x: 0, w: 400 }, { k: 'lightrect', x: 300, y: 120, r: 60, c: 'fire', a: 0.5 }],
      objs: [DOOR(360, 'aud', 30, 'Auditorium')],
      first: ['Smoke rolls along the ceiling. Somewhere above, someone is hammering on a door.', 'And screaming. I can\'t hear it. I can see the dust jump with every blow.']
    },
    aud: {
      name: 'Auditorium', theme: 'cinema', w: 560, dark: 0.6,
      props: [{ k: 'screen', x: 200, w: 180, on: true }, { k: 'fire', x: 470, w: 30, h: 26 }, { k: 'smoke', x: 0, w: 560 }, { k: 'seats', x: 0, n: 40, fg: true }],
      objs: [
        DOOR(10, 'lobby', 340, 'Lobby'),
        { x: 260, w: 60, label: 'The screen', use: ['The projector is running. On the screen: home movies. Lake Wren, 1971.', 'Kids diving off the dock. A little girl with a red ribbon, waving at the camera.', 'The camera pans to the counselors. Five of them laughing. The sixth is holding the camera. I see his shadow. Tall. Thin.'] },
        DOOR(420, 'booth', 40, 'Projection booth stairs')
      ]
    },
    booth: {
      name: 'Projection booth', theme: 'cinema', w: 320, dark: 0.65,
      props: [{ k: 'projector', x: 130, on: true }, { k: 'fire', x: 20, w: 30, h: 30 }, { k: 'smoke', x: 0, w: 320 }],
      objs: [
        DOOR(60, 'aud', 400, 'Stairs down'),
        { k: 'door', x: 240, w: 22, label: 'Chained door', id: 'cdoor', use: [{ if: 'reels', then: ['The chain is off.'], else: [
          [HO, 'Who\'s there?! Help me! He chained it — it\'s on a timer — the lock\'s wired to the projector!'], [E, 'Henry Ostrow? Greywater P.D.!'],
          [HO, 'The reels! He said load the reels in the order of that night! The swim, the shout, the silence — and the lie! The lie is last!'],
          [HO, 'Hurry, for God\'s sake, the floor\'s getting hot!'], { set: 'clue' }, { obj: 'Load the film reels in order: the swim, the shout, the silence, the lie.' }
        ] }] },
        { k: 'item', x: 160, w: 20, c: '#555', label: 'Film reels', use: [{ if: 'reels', then: ['Spinning.'], else: [{ puzzle: { type: 'sequence', title: 'FILM REELS', hint: 'Six reels, each with a label written in grease pencil.', symbols: ['SWIM', 'SONG', 'SHOUT', 'DAWN', 'SILENCE', 'LIE'], answer: [0, 2, 4, 5], time: 60, wrongMsg: 'THE PROJECTOR JAMS' }, ok: [
          { set: 'reels' }, { sfx: 'door' }, 'Something clunks inside the door. The chain drops.', { prop: { id: 'cdoor', open: true } }, { prop: { id: 'henry', x: 270 } },
          [HO, 'You... you\'re the Marr boy. Oh God. Oh God, I\'m sorry.'], [HO, 'It wasn\'t you. You were asleep. We were all drunk at the bonfire. She wanted to see the moon on the water.'],
          [HO, 'He took her out in the boat. She stood up. She fell in. And he just — sat there. He said the water was too cold.'],
          [HO, 'He rowed back and woke us up and told us what we were going to say. And we said it. We said it for eighteen years. His name is V—'],
          { sfx: 'metal' }, { shake: 1 }, { sfx: 'fire' }, { prop: { id: 'henry', x: 999 } }, 'The ceiling comes down between us. A beam, wrapped in flame.', 'When the smoke clears, Henry Ostrow isn\'t moving.',
          'On the projector, threaded where the film should be: a cassette. Number six.',
          TAPE('NO. 006 — H. OSTROW', "Henry filmed everything that summer. Henry kept the reels.\n\nHenry thought fire would keep his secrets. So I gave him fire.\n\nSix of six, Elias. The counselors are closed.\n\nBut an archive is never finished. There is one more tape. Pending."),
          { shot: 'cinema_fire' }, 'I get out through the fire exit with my coat smoking. Behind me, the Rialto roof falls in.', 'Six of six. And one more tape. Pending.', { end: true }
        ], timeout: [{ die: 'THE BOOTH BURNED' }] }] }] },
        NPC('OSTROW', 999, '', null, { id: 'henry', lying: true })
      ]
    }
  }
};
CHAPTERS.push(CHAPTER_15);

// ============================== CHAPTER 16 ==============================
CHAPTERS.push({
  title: 'Reyes', music: 'drone',
  intro: [{ shot: 'black' }, { sfx: 'phone' }, 'A message on my machine. 1:14 AM.', [RY, '(recorded) Eli, it\'s me. I traced the deck. The TEAC. The hospital staff list from \'72 — there\'s a name on it — Eli, it\'s —'], { sfx: 'static' }, 'Static. Then a dial tone.', { shot: 'reyes_apt' }, 'Her door is open. Her door is never open.'],
  start: { room: 'rapt', x: 40 }, obj: 'Search Reyes\'s apartment.',
  rooms: {
    rapt: {
      name: "Dana Reyes's apartment", theme: 'apartment', w: 440, dark: 0.72,
      props: [{ k: 'window', x: 360, y: 34 }, { k: 'sofa', x: 60 }, { k: 'lamp', x: 120, off: true }, { k: 'table', x: 170, w: 40 }, { k: 'chair', x: 215 }, { k: 'desk', x: 270 }, { k: 'blood', x: 230, w: 8 }],
      objs: [
        { k: 'frame', x: 130, y: 56, w: 22, face: true, label: 'Photograph', use: ['Dana at the academy, 1981. Proud. Squinting into the sun.', 'Her badge number is on her chest: 2291.'] },
        { k: 'radio', x: 175, w: 20, label: 'Answering machine', use: [{ sfx: 'tape' }, TAPE('ANSWERING MACHINE — 1 NEW MESSAGE', "[a calm voice, very close to the microphone]\n\nDetective. She was so brave. She found my name before you did.\n\nThat's always been the trouble with you, Elias. Everyone finds it before you do.\n\nI left you a tape on the table. Don't keep her waiting.")] },
        { k: 'cassette', x: 190, w: 12, label: 'Cassette on the table', once: true, use: [IT('tape007', 'Cassette No. 007', "'NO. 007 — D. REYES (PENDING)'"), TAPE('NO. 007 — D. REYES (PENDING)', "Water remembers, Detective.\n\nCome to where the city drinks.\n\nYou have until the tank is full. You know how long it takes to drown. You've known since you were ten."), [E, 'Where the city drinks.'], 'The Greywater Waterworks. On the reservoir.', { set: 't7' }, { obj: 'Check Reyes\'s desk, then get to the Waterworks.' }] },
        { k: 'keypad', x: 300, w: 12, label: 'Locked desk drawer', use: [{ if: 'drawer', then: ['Empty.'], else: [{ puzzle: { type: 'keypad', title: 'DESK DRAWER', hint: 'Cops use the same four numbers for everything.', code: '2291' }, ok: [{ set: 'drawer' },
          { note: "TEAC A-3340 → Greywater State → Ward C\nWard C staff list 1972 → resident: V. HALLOWAY\nCamp Wren roster 1971 → head counselor: V. H???\n\nSAME MAN??\n\nEli's doctor. Since he was 11.\nTell him in person. He goes strange whenever I say the name. Like he can't hear it.", title: "DANA'S NOTEBOOK" },
          'I read the name four times. V. Halloway.', { glitch: 1 }, '...Each time I reach the end of the line, I can\'t remember the beginning. Like a word in a dream.', 'She knew. She said I go strange.', { obj: 'Get to the Greywater Waterworks.' }] }] }] },
        DOOR(400, 'rapt', 40, 'Leave', { if: 't7', to: 'rapt', use: [{ end: true }] })
      ]
    }
  }
});

// ============================== CHAPTER 17 ==============================
CHAPTERS.push({
  title: 'The Waterworks', music: 'tension',
  intro: [{ shot: 'water_tank' }, 'The Greywater Waterworks. Built 1911. Eleven million gallons.', 'Somewhere inside, one tank is filling.'],
  start: { room: 'outside', x: 40 }, obj: 'Find Reyes.',
  rooms: {
    outside: {
      name: 'Pump station', theme: 'street', w: 360, rain: true, dark: 0.55,
      props: [{ k: 'car', x: 10, lights: true }, { k: 'fence', x: 120, w: 100 }, { k: 'streetlamp', x: 250 }],
      objs: [DOOR(320, 'pumphall', 30, 'Pump hall', { facade: 'concrete' })]
    },
    pumphall: {
      name: 'Pump hall', theme: 'water', w: 520, dark: 0.8,
      props: [{ k: 'pipes', x: 60, n: 4, drip: true }, { k: 'pipes', x: 330, n: 3 }, { k: 'bulb', x: 200, y: 50, flick: true }, { k: 'bulb', x: 420, y: 50 }],
      objs: [
        DOOR(10, 'outside', 310, 'Outside'),
        DOOR(240, 'control', 30, 'Control room', { lock: 'tank', lockMsg: ['Control room. Find Dana first.'] }),
        DOOR(480, 'tankroom', 30, 'Tank room')
      ],
      first: [{ killer: { x: 250, mode: 'walk', dir: 1, speed: 30 } }, 'A shape at the far end of the hall, walking away. It doesn\'t hurry.', 'It doesn\'t have to. It knows where I\'m going.']
    },
    tankroom: {
      name: 'Tank No. 3', theme: 'water', w: 360, dark: 0.7,
      props: [{ k: 'tank', id: 'tnk', x: 150, w: 90, level: 0.55, person: true }, { k: 'pipes', x: 280, n: 2 }],
      objs: [
        DOOR(10, 'pumphall', 470, 'Pump hall'),
        { x: 160, w: 70, ifnot: 'drained', label: 'The tank', use: [{ sfx: 'splash' }, 'Dana. Inside the glass, chained to the ladder. The water is at her chest and climbing.', 'She sees me. She shouts. I read her lips.', [RY, 'CONTROL ROOM! THE VALVES! GO!'], { set: 'tank' }, { obj: 'Get to the control room in the pump hall. Drain the tank.' }] },
        NPC('REYES', 260, 'Dana', [[RY, '(coughing) Eli... you came.'], [RY, 'He talked to me. Through the pipes. The whole time the water was rising. So calm. Like he was helping me.'],
          [RY, '"Count backwards with me, Dana. Ten. Nine." Like a doctor, Eli.'], { glitch: 1.5 }, { sfx: 'stinger' }, { shot: 'clinic' },
          [HW, '(memory) Close your eyes. Count backwards with me, Elias. Ten.'], { shot: null },
          [E, '...I know that voice.'], [RY, 'Say it. Say his name, Eli. Please.'], [E, 'Halloway.'], 'This time, it stays.', { end: true }], { if: 'drained', dir: -1 })
      ]
    },
    control: {
      name: 'Control room', theme: 'water', w: 320, dark: 0.7,
      props: [{ k: 'valve', x: 60 }, { k: 'valve', x: 90, c: '#2a5a2a' }, { k: 'valve', x: 250 }],
      objs: [
        DOOR(10, 'pumphall', 230, 'Pump hall'),
        { k: 'switchbox', x: 150, w: 20, label: 'Valve control panel', use: [{ if: 'drained', then: ['Draining.'], else: [{ puzzle: { type: 'switches', mode: 'lights', title: 'TANK 3 — DRAIN VALVES', hint: 'Open every valve. Each wheel turns its neighbours. She has less than a minute.', n: 6, init: [1, 0, 0, 1, 0, 0], time: 50, okMsg: 'DRAINING' }, ok: [
          { set: 'drained' }, { prop: { id: 'tnk', level: 0.05, person: false } }, { sfx: 'splash' }, { music: 'drone' }, 'Somewhere below, eleven million gallons change their minds.', { obj: 'Go to Dana.' }
        ], timeout: [{ die: 'DANA DROWNED' }] }] }] }
      ]
    }
  }
});

// ============================== CHAPTER 18 ==============================
CHAPTERS.push({
  title: 'Static Self', music: 'drone',
  intro: [{ shot: 'halloway_house' }, 'Ashgrove Hill. The house of Dr. Victor Halloway.', 'Dana is in the hospital with two officers on her door. The Captain doesn\'t believe me yet. He will.', 'One light is on. His car is gone.'],
  start: { room: 'porch', x: 40 }, obj: 'Search Halloway\'s house.',
  rooms: {
    porch: {
      name: 'Ashgrove Hill', theme: 'forest', w: 360, rain: true, dark: 0.6,
      props: [{ k: 'car', x: 10, lights: true, c: '#2a2218' }, { k: 'tree', x: 170 }],
      objs: [DOOR(320, 'study', 40, 'Front door')]
    },
    study: {
      name: 'Study', theme: 'office', w: 480, dark: 0.75,
      props: [{ k: 'shelf', x: 40 }, { k: 'shelf', x: 72 }, { k: 'desk', x: 170, typewriter: true }, { k: 'lamp', x: 230 }, { k: 'clock', x: 290 }, { k: 'window', x: 330, y: 36 }],
      objs: [
        DOOR(10, 'porch', 300, 'Front door'),
        { k: 'frame', x: 120, y: 56, w: 22, c: '#4a5a4a', label: 'Framed photo', use: ['Lake Wren, 1971. The same photo as the Polaroid. Six counselors on the dock.', 'In this copy, the sixth face isn\'t scratched out. Twenty-two years old. Thin. Smiling.', 'Victor Halloway.'] },
        NOTE(200, 'Letter on the desk', 'A LETTER, ADDRESSED TO ME', "Elias —\n\nYou made it. I always knew you would, eventually.\n\nOur sessions that mattered, in the order they mattered:\nthe ninth, when you began to trust me;\nthe fourteenth, when you forgot the boat;\nthe thirty-first, when you believed it was your hand.\n\nThe safe will remind you.\n— V."),
        { k: 'safe', x: 380, w: 24, label: 'Wall safe', use: [{ if: 'sess', then: ['Empty.'], else: [{ puzzle: { type: 'dial', title: 'WALL SAFE', hint: 'Three sessions.', combo: [9, 14, 31], max: 40 }, ok: [
          { set: 'sess' }, 'Two reels of tape, labelled in his tidy hand.',
          TAPE('E. MARR — SESSION 31 (1975)', "VH: Count backwards with me. Ten... nine...\nVH: You're on the dock. Clara's hand is in yours. What happens?\nEM (age 14): I'm... I'm in the cabin. I'm asleep.\nVH: No. You're on the dock. Her hand is in yours. What do you do?\nEM: ...I let go.\nVH: Good. You let go. Say it again.\nEM: I let go.\nVH: Again.\nEM: I let go."),
          TAPE('E. MARR — SESSION 112 (1989)', "VH: When the tapes come, Elias, you will find them. You'll go where they tell you.\nVH: You'll find the people who lied about you. And when it's over, you will remember doing it. All of it.\nVH: You'll remember wearing the mask.\nVH: And then you'll go back to the lake, where it began.\nVH: Ten... nine..."),
          { sfx: 'stinger' }, [E, 'He wanted me to believe I was the Archivist.'], 'A guilty detective. A grief-crazed brother. A complete, closed story.', { obj: 'Go down to the basement.' }
        ] }] }] },
        DOOR(440, 'basement', 40, 'Basement', { lock: 'sess', lockMsg: ['Locked. The key must be somewhere... no. It\'s bolted from this side. I just haven\'t had the nerve to open it.'] })
      ]
    },
    basement: {
      name: 'Basement', theme: 'archive', w: 400, dark: 0.7, music: 'tension',
      props: [{ k: 'monitors', x: 100, cols: 8, rows: 3 }],
      objs: [
        DOOR(10, 'study', 420, 'Stairs up'),
        { x: 130, w: 120, label: 'Monitors', use: ['Two dozen screens. Every screen is a room I know.', 'My kitchen. My bedroom. The bathhouse. The belfry. Dana\'s apartment. My hallway, from the light fixture.', 'On one screen, a man in a long coat is sitting in my living room, in the dark, watching my television.', 'Watching channel zero.'] },
        NOTE(300, 'Note pinned to a monitor', '', "Come home to the archive, Elias.\nBeneath the clinic, where we keep everything.\n\nCome alone. Bring the boy.", { use: [{ note: "Come home to the archive, Elias.\nBeneath the clinic, where we keep everything.\n\nCome alone. Bring the boy.", title: '' }, 'The clinic. Every Thursday for seventeen years, he kept it under my feet.', { end: true }] })
      ]
    }
  }
});

// ============================== CHAPTER 19 ==============================
CHAPTERS.push({
  title: 'The Archive', music: 'drone',
  intro: [{ shot: 'clinic' }, 'The clinic at 3 AM. The waiting room I have sat in eight hundred times.', 'I always wondered why his office was so cold.'],
  start: { room: 'office', x: 40 }, obj: 'Find the way down to the archive.',
  rooms: {
    office: {
      name: "Halloway's office", theme: 'clinic', w: 400, dark: 0.85,
      props: [{ k: 'window', x: 330, y: 34 }, { k: 'chair', x: 150 }, { k: 'clock', x: 100 }, { k: 'lamp', x: 200, off: true }],
      objs: [
        { k: 'shelf', x: 260, w: 30, label: 'Bookshelf', use: [{ if: 'stair', then: ['The shelf stands open.'], else: ['Psychiatry texts. One spine is worn smooth with handling: "The Interpretation of Dreams."', 'I pull it. Something clicks behind the wall.', { sfx: 'door' }, { shake: 0.3 }, 'The bookshelf swings inward. Stone steps go down into the dark.', { set: 'stair' }] }] },
        DOOR(300, 'corridor', 40, 'Hidden stairs', { if: 'stair' })
      ]
    },
    corridor: {
      name: 'The Archive', theme: 'archive', w: 700, dark: 0.88, music: 'tension',
      props: [{ k: 'tapeshelf', x: 60 }, { k: 'tapeshelf', x: 100 }, { k: 'tapeshelf', x: 200 }, { k: 'tapeshelf', x: 380 }, { k: 'tapeshelf', x: 420 }, { k: 'tapeshelf', x: 560 }, { k: 'bulb', x: 160, y: 44, r: 40 }, { k: 'bulb', x: 500, y: 44, r: 40, flick: true }],
      objs: [
        DOOR(10, 'office', 300, 'Stairs up'),
        NOTE(150, 'Index card', 'ARCHIVE INDEX', "000 — C. MARR — LAKE WREN — 07/19/71 — VAULT\n001 — E. MARR (invitation)\n002 — M. KESSLER\n003 — J. CRANE\n004 — P. VANCE\n005 — A. MORENO\n006 — H. OSTROW\n007 — D. REYES (pending)\n008 — E. MARR (pending)", { y: 110 }),
        HIDE(300, 'Shelf alcove'), HIDE(470, 'Shelf alcove'),
        { k: 'tapeshelf', x: 240, w: 34, label: 'Shelves', use: ['Thousands of tapes. Every session. Every patient. Years of them.', 'A row of labels: E. MARR — 1972 to 1989. Eight hundred tapes of my voice.'] },
        { k: 'keypad', x: 630, w: 12, label: 'Vault keypad', use: [{ if: 'vault', then: ['Open.'], else: [{ puzzle: { type: 'keypad', title: 'VAULT', hint: 'Tape 000.', code: '0719' }, ok: [{ set: 'vault' }] }] }] },
        DOOR(660, 'vault', 40, 'Vault', { metal: true, lock: 'vault', lockMsg: ['A steel vault door. Keypad lock.'] })
      ],
      first: [{ killer: { mode: 'patrol', x: 520, a: 250, b: 610, speed: 28, sight: 60, dir: -1 } }, 'Footsteps between the shelves. Slow. Patient.', 'He\'s down here with me. He walks the aisles like a librarian.', { obj: 'Reach the vault without being seen. Hide in the alcoves.' }]
    },
    vault: {
      name: 'The vault', theme: 'archive', w: 320, dark: 0.8, music: 'memory',
      props: [{ k: 'tapeshelf', x: 30 }, { k: 'tapeshelf', x: 250 }, { k: 'bulb', x: 160, y: 46 }, { k: 'table', x: 140, w: 40 }],
      objs: [
        { k: 'radio', x: 150, w: 20, label: 'Tape 000', once: true, use: [
          { sfx: 'tape' },
          TAPE('NO. 000 — C. MARR — LAKE WREN, 7/19/71', "[recorded 1971. A young man's voice. Wind. Water lapping.]\n\nVH: There. You see it? The moon on the water.\nCM: It's so big!\nVH: Careful. Sit down, Clara. Sit — \n[a splash]\nVH: Clara? ...Clara.\n[thirty seconds of water. He does not move.]\nVH: It's too cold. It's too cold.\nVH: [very quietly] Recording off."),
          { music: 'silence' }, 'He recorded it. He recorded himself letting her drown. And he kept it. For eighteen years.',
          { sfx: 'door' }, { prop: { id: 'hw', x: 270 } }, [HW, 'Hello, Elias. You found her.'],
          [E, 'You were the head counselor. You took her out on the boat.'], [HW, 'I was twenty-two. I\'d been drinking. She stood up. And the water was so very cold.'],
          [HW, 'So I rowed back. I woke the others. I told them what we would say. A child\'s mistake. Nobody punishes a child.'],
          [HW, 'And then they sent me a broken little boy, and I fixed you. Every Thursday. For seventeen years.'],
          [E, 'And the others?'], [HW, 'Martin wanted to confess. Confession reopens a file. So I closed it. All of them.'],
          [HW, 'And you were the last tape. The Archivist, unmasked. A detective who drowned himself in the lake where his sister died. Such a complete story.'],
          [HW, 'Come to the lake, Elias. Let\'s finish our session.'],
          { sfx: 'static' }, { flicker: 2 }, { prop: { id: 'hw', x: 999 } }, 'The bulb pops. When my eyes adjust, the doorway is empty.', 'I know where he\'s going. I\'ve always known.', { end: true }
        ] },
        NPC('HALLOWAY', 999, '', null, { id: 'hw' })
      ]
    }
  }
});

// ============================== CHAPTER 20 ==============================
CHAPTERS.push({
  title: 'Dead Air', music: 'finale',
  intro: [{ shot: 'lake' }, 'Lake Wren. 4:50 AM. November 30th, 1989.', 'The rain has stopped for the first time in thirty days. The lake is black glass.', 'Somewhere far behind me, sirens. Dana must have made the Captain listen.', 'They\'re too far away.'],
  start: { room: 'trail', x: 40 }, obj: 'Go to the dock.',
  rooms: {
    trail: {
      name: 'The shore', theme: 'lake', w: 420, dark: 0.5, fog: true,
      props: [{ k: 'tree', x: 80 }, { k: 'tree', x: 220 }, { k: 'car', x: -20, lights: true }],
      objs: [
        NPC('CLARA', 300, 'Clara', [[CL, 'He\'s at the end of the dock, Eli. He has a tape for you.'], [CL, 'He wants you to go in the water. Like me.'], [CL, 'Don\'t count with him. Remember it right. The moon, the boat, him, the water.'], [CL, 'Not your hand. It was never your hand.']], { dir: -1 }),
        PATH(392, 'dock', 30, 'Walk out onto the dock')
      ]
    },
    dock: {
      name: 'The dock', theme: 'lake', w: 480, dark: 0.5, fog: true, music: 'finale',
      props: [{ k: 'dock', x: 60, w: 420, y: 148, water: true }, { k: 'boat', x: 430, y: 158 }],
      objs: [
        NPC('HALLOWAY', 400, 'Dr. Halloway', [{ if: 'free', then: [{ run: 'choice' }], else: [{ if: 'tried', then: [[HW, 'Shall we try again? Close your eyes.']], else: [
          [HW, 'Right on time. You were always punctual, Elias. Even as a boy.'], [E, 'It\'s over, Doc. Dana is alive. They know.'],
          [HW, 'They know what you tell them. And what will you tell them? You can\'t even keep my name in your head for more than a minute.'],
          [HW, 'Close your eyes. Count backwards with me. Ten. Nine.'], { set: 'tried' }] },
          { glitch: 2 }, { sfx: 'static' }, { music: 'memory' },
          { puzzle: { type: 'sequence', title: 'REMEMBER', hint: 'He is counting. Hold on to what really happened, in order.', symbols: ['MY HAND', 'THE MOON', 'LETTING GO', 'THE BOAT', 'VICTOR', 'THE WATER'], answer: [1, 3, 4, 5], wrongMsg: "THAT'S WHAT HE TOLD YOU", okMsg: 'I REMEMBER' }, ok: [
            { music: 'finale' }, { set: 'free' }, [E, 'The moon. The boat. You. The water.'], [E, 'I was asleep in the Bear cabin, Victor. Bear goes to sleep first.'],
            'For the first time in seventeen years, Dr. Halloway has nothing to say.', { run: 'choice' }
          ], fail: [[HW, 'Seven... six... You let go, Elias.'], 'My feet are moving toward the edge of the dock. I didn\'t tell them to.', 'No. NO. I drag myself back.', { obj: 'Face Halloway again. Remember it right.' }] }
        ] }], { dir: -1 })
      ]
    }
  },
  scripts: {
    choice: [
      'He holds out a cassette. The label reads: "008 — E. MARR."', [HW, 'Then let\'s hear it from you, one more time. Press play, Elias. Hear yourself say it.'],
      { choice: ['STOP THE TAPE', 'PRESS PLAY'], q: 'The last tape.', then: [
        [{ sfx: 'metal' }, 'I drop the cassette on the boards and put my heel through it. Plastic cracks. Tape spills out like black water.',
          'I draw the revolver from my coat. My hand is steady. My hand has always been steady.', [HW, 'You won\'t. You never could do anything, Elias. That\'s why I chose you.'],
          [E, 'I\'m not ten anymore.'], { sfx: 'gun' }, { shake: 0.5 }, 'I fire into the planks at his feet. He stumbles back and sits down hard at the edge of the dock.', 'When the cuffs click shut, he starts to count. Backwards. Quietly. Nobody listens.',
          { shot: 'dawn' }, { music: 'finale' }, 'Dana arrives with the sun, half the precinct behind her.', [RY, 'Eli. Are you okay?'], [E, 'No. But I remember.'],
          'At the end of the dock, for just a moment, a little girl with a red ribbon lifts her hand and waves.', 'I wave back. Then she is just light on the water.', { credits: 'A' }],
        [{ sfx: 'tape' }, { music: 'musicbox' }, 'I take the tape. I don\'t know why. My hands know why.', 'He puts a small recorder in my palm. I press play.',
          TAPE('008 — E. MARR', "EM (age 11): I let go.\nEM (age 12): I let go.\nEM (age 14): I let go.\nEM (age 19): I let go.\nEM (age 28): I let go.\nEM (age 28): I let go. I let go. I let go. I let go. I let go. I let go."),
          { glitch: 3 }, { shot: 'static' }, { music: 'silence' }, 'The static gets louder. Or I get quieter.', { shot: 'lake' },
          'They found my car at Lake Wren the next morning. They found the archive. They found Dr. Victor Halloway sitting at the end of the dock with a tape recorder in his lap, rewinding.',
          'They never found me.', { shot: 'static' }, 'But some nights, on channel zero, between the stations, if you listen very carefully...', 'You can hear someone counting.', { credits: 'B' }]
      ] }
    ]
  }
});
