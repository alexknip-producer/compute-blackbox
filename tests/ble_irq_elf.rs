// SPDX-License-Identifier: GPL-3.0-only
// Investigation harness. Build against the pinned WL82 model in docs/M9-BLE-08-INVESTIGATION.md.
use fm1_emu::{
    ble_central::{Central, CentralConfig, Step},
    cpu::Cpu,
    firmware::Firmware,
};
use std::{env, fs, path::Path};

const RETURN: u32 = 0xffff_fffe;
const CHECKPOINT_STEPS: u64 = 100_000;

fn read(cpu: &Cpu, address: u32) -> u32 {
    cpu.bus.read(address, 4).unwrap()
}

fn run_to(cpu: &mut Cpu, destination: u32, limit: u32) {
    for _ in 0..limit {
        if cpu.pc == destination && !cpu.in_interrupt() {
            return;
        }
        cpu.step().unwrap();
    }
    panic!("did not reach {destination:#010x}, PC {:#010x}", cpu.pc);
}

fn call(cpu: &mut Cpu, function: u32, args: &[u32]) -> u32 {
    let sp = cpu.sr[14];
    cpu.pc = function;
    cpu.sr[3] = RETURN;
    cpu.r[..args.len()].copy_from_slice(args);
    run_to(cpu, RETURN, 15_000_000);
    assert_eq!(sp, cpu.sr[14]);
    cpu.r[0]
}

// Let the modeled controller generate interrupts against a foreground context with known registers.
// The instruction is an existing branch to itself. No CPU fault handler is invoked.
fn wait_for(cpu: &mut Cpu, idle_pc: u32, done: impl Fn(&Cpu) -> bool) {
    cpu.pc = idle_pc;
    let regs = std::array::from_fn(|i| 0x7351_0200 + 17 * i as u32);
    cpu.r = regs;
    let (sp, ssp, psr, rets) = (cpu.sr[14], cpu.sr[13], cpu.sr[5], cpu.sr[3]);
    for _ in 0..2_000 {
        cpu.run_steps(CHECKPOINT_STEPS).unwrap();
        if done(cpu) {
            run_to(cpu, idle_pc, 100_000);
            assert_eq!(cpu.r, regs, "IRQ changed a general register");
            assert_eq!(
                (cpu.sr[14], cpu.sr[13], cpu.sr[5], cpu.sr[3]),
                (sp, ssp, psr, rets)
            );
            return;
        }
    }
    panic!("radio event timeout, PC {:#010x}", cpu.pc);
}

// Exercise both direct calls in the production raw_transfer stereo loop. Observe
// the actual call instruction's RETS and SP independently of the probe.
fn check_scale_return(cpu: &mut Cpu, fw: &Firmware) -> Vec<u32> {
    let sym = |name: &str| fw.symbols[name];
    let scratch = (sym("ota_dec") + 3) & !3;
    let (rx, tx) = (scratch + 32, scratch + 160);
    let sample = sym("scale_sample");
    let boot = read(cpu, sym("exception_log") + 4);
    cpu.bus.write(sym("scale_history") + 4, boot, 4).unwrap();
    cpu.interrupts_enabled = false;
    let input = [0x7fffffu32, 0x800000, 32, 0xffffe0];
    let output = [0x7fffffu32, 0xff800000, 64, (-64i32) as u32];
    let mut slot = 0;
    let mut rets = 0;
    for words in [16, 32] {
        for active in [false, true] {
            cpu.bus
                .write(
                    sym("bt_active_cookie"),
                    if active { 0x424c4506 } else { 0 },
                    4,
                )
                .unwrap();
            cpu.bus.write(sample, 0, 4).unwrap();
            for (i, value) in [0, 2 << 24, 2 << 24, 0, 0, 0].into_iter().enumerate() {
                cpu.bus.write(scratch + 4 * i as u32, value, 4).unwrap();
            }
            for i in 0..words {
                cpu.bus.write(rx + 4 * i, input[i as usize % 4], 4).unwrap();
                cpu.bus.write(tx + 4 * i, 0, 4).unwrap();
            }
            let sp = cpu.sr[14];
            cpu.pc = sym("raw_transfer");
            cpu.sr[3] = RETURN;
            cpu.r[..4].copy_from_slice(&[scratch, rx, tx, words]);
            let mut visits = 0;
            for _ in 0..12000 {
                if cpu.pc == RETURN {
                    break;
                }
                if cpu.pc == sym("scale_traced") {
                    visits += 1;
                    slot = cpu.sr[14] - 4;
                    rets = cpu.sr[3];
                }
                cpu.step().unwrap();
            }
            assert_eq!((cpu.pc, cpu.sr[14]), (RETURN, sp));
            assert_eq!(visits, if active { words } else { 0 });
            for i in 0..words {
                assert_eq!(read(cpu, tx + 4 * i), output[i as usize % 4]);
            }
            if active {
                let actual: Vec<_> = (0..5).map(|i| read(cpu, sample + 4 * i)).collect();
                assert_eq!(actual, [2, slot, rets, rets, rets]);
            } else {
                assert_eq!(read(cpu, sample), 0);
            }
        }
    }
    vec![1, boot, 0x02010000, 2, slot, rets, rets, rets]
}

// Exercise the real exception stub with known entry registers. The model lacks
// silicon bus-master attribution. Supply register values only for this fixture.
fn check_journal(cpu: &mut Cpu, firmware: &Firmware) {
    let sym = |name: &str| firmware.symbols[name];
    cpu.bus.write(0x1eee004, 2, 4).unwrap(); // hold the separate model worker
    cpu.bus.set_mmio_stubs(vec![
        (0x1eee360, 0x1eee37c, 0),
        (0x1eef000, 0x1eef07c, 0x1234),
        (0x1eef200, 0x1eef27c, 0x5678),
        (0x1eef3c4, 0x1eef3d0, 0),
    ]);
    for i in 0..8 {
        cpu.bus.write(0x1eee360 + 4 * i, 0x100 + i, 4).unwrap();
    }
    let base = sym("exception_log");
    let scale_report = firmware
        .symbols
        .contains_key("scale_traced")
        .then(|| check_scale_return(cpu, firmware));
    let mut original = Vec::new();
    for (n, core) in [0u32, 1, 1, 0, 1, 0, 0, 1].into_iter().enumerate() {
        cpu.interrupts_enabled = false;
        cpu.sr[6] = core;
        let regs = std::array::from_fn(|i| 0x76540000 + (n as u32) * 16 + i as u32);
        cpu.r = regs;
        cpu.sr[0] = 0x2010000 + 2 * n as u32;
        cpu.sr[3] = 0x2021000 + 2 * n as u32;
        let top = if core == 0 {
            sym("_sstack_top")
        } else {
            sym("fm1_cpu1_sstack_top")
        };
        cpu.sr[13] = top;
        cpu.sr[14] = top;
        for i in 0..4 {
            cpu.bus
                .write(0x1eef1c4 + core * 0x200 + 4 * i, 0x44440000 + i, 4)
                .unwrap();
        }
        cpu.pc = sym("fm1_fatal_stubs") + 6;
        run_to(cpu, sym("fm1_fault_c"), 10_000);
        if n < 6 {
            let slot = [0, 3, 4, 1, 5, 2][n];
            let entry = base + 16 + slot * 180;
            let words: Vec<_> = (0..45).map(|i| read(cpu, entry + i * 4)).collect();
            assert_eq!(words[0], n as u32 + 1);
            assert_eq!(words[1], 3);
            assert_eq!(words[4], 1);
            assert_eq!(&words[7..23], &regs);
            assert_eq!(words[23], 0x2010000 + 2 * n as u32);
            assert_eq!(words[31], top - 4);
            assert_eq!(words[32], 0x2021000 + 2 * n as u32);
            assert_eq!(
                words[33..37],
                [0x44440000, 0x44440001, 0x44440002, 0x44440003]
            );
            assert_eq!(words[41], 0x104); // AXI_RD_INV_ID
            original.push((entry, words));
        }
    }
    assert_eq!((read(cpu, base + 8), read(cpu, base + 12)), (1, 1));
    for (entry, words) in &original {
        for (i, w) in words.iter().enumerate() {
            assert_eq!(read(cpu, *entry + i as u32 * 4), *w);
        }
    }
    cpu.sr[6] = 0;
    // The model defaults to POR. Set the P33 reset source for this warm boot.
    cpu.bus.write(0x13e08, 0, 4).unwrap();
    cpu.bus.write(0x13e08, 1, 4).unwrap();
    for byte in [0, 0x12, 0x40] {
        cpu.bus.write(0x13e0c, byte, 4).unwrap();
        cpu.bus.write(0x13e08, 0x11, 4).unwrap();
    }
    cpu.bus.write(0x13e08, 0, 4).unwrap();
    cpu.bus
        .write(sym("bt_active_cookie"), 0x424c4506, 4)
        .unwrap();
    cpu.pc = firmware.entry;
    run_to(cpu, sym("run"), 10_000_000);
    for (entry, words) in original {
        for (i, w) in words.iter().enumerate() {
            assert_eq!(read(cpu, entry + i as u32 * 4), *w);
        }
    }
    // Freeze a manual USB transaction, then intercept each production reply at
    // the transport boundary. Feed a matching 07-layout CPU0 record and frame.
    let old = sym("fm1_crash");
    let ring = sym("fm1_crash_ctx") + 80;
    for (offset, value) in [
        (0, 0x43525348),
        (4, 1),
        (8, 1),
        (12, 0x496),
        (16, 0x02000498),
    ] {
        cpu.bus.write(old + offset, value, 4).unwrap();
    }
    for (offset, value) in [(0, 1), (4, 0x496), (8, 0xdeadbeef), (72, 0x01c78000)] {
        cpu.bus.write(ring + offset, value, 4).unwrap();
    }
    let request = sym("ota_dec") + 6; // command follows the SysEx envelope
    let mut page = |index: u8| {
        let sp = cpu.sr[14];
        for (i, b) in [58, 42, 0, 0, 0, index, 0].into_iter().enumerate() {
            cpu.bus.write(request + i as u32, b as u32, 1).unwrap();
        }
        cpu.pc = sym("bt_diagnostic_exchange");
        cpu.r[0] = request;
        run_to(cpu, sym("ota_send_msg"), 150_000);
        let reply = cpu.r[1];
        assert_eq!(cpu.bus.read(reply + 7, 1).unwrap(), 0);
        let words: Vec<_> = (8..cpu.r[2])
            .step_by(4)
            .map(|i| read(cpu, reply + i))
            .collect();
        cpu.sr[14] = sp;
        words
    };
    let capabilities = page(1)[14];
    assert_ne!(capabilities & 16, 0);
    if let Some(expected) = scale_report {
        assert_ne!(capabilities & 64, 0);
        assert_eq!(page(26), expected);
        println!(
            "PASS DMA8/16 scale samples, DSP output, first CPU0 snapshot and post-reset USB page"
        );
    }
    if capabilities & 128 != 0 {
        let saved=page(27);
        assert_eq!(saved.len(),14);
        assert_eq!(saved[1],6,"first wet rejection survived warm reset");
        assert!(saved[8]>=20);
        for (free, limit) in saved[10..].iter().zip([24320,7936,2560,256]) {
            assert!(*free>0 && *free<=limit,"stack margin {free}/{limit}");
        }
        println!("PASS retained audio diagnostic; model stack marks USP/SSP {:?}", &saved[10..]);
    }
    if capabilities & 32 != 0 {
        let expected = Path::new(&std::env::args().nth(1).unwrap())
            .parent()
            .unwrap()
            .file_name()
            .unwrap()
            .to_str()
            .unwrap()
            .to_owned();
        let data: Vec<_> = page(25).into_iter().flat_map(u32::to_le_bytes).collect();
        assert_eq!(&data[..expected.len()], expected.as_bytes());
    }
    assert_eq!(page(9), [1, 1, 1, 4, 6, 2, 3, 5]);
    let first = [page(10), page(11)].concat();
    assert_eq!(first[0], 1);
    assert_eq!(first[23], 0x2010000);
    assert_eq!(first[41], 0x104);
    assert_eq!(page(23)[0], 2); // first CPU1 capture sampled CPU0
    let legacy = page(24);
    assert_eq!(
        (legacy[2], legacy[3], legacy[14], legacy[30], legacy[32]),
        (0x496, 0x02000498, 0xdeadbeef, 0x01c78000, 1)
    );
    println!("PASS injected exception frames, per-core overflow and warm restart retention");
}

// Use the linked SDK callback entry, physical arena, bank bits and real DSP.
fn check_dma_windows(cpu: &mut Cpu, fw: &Firmware) {
    let sym = |s: &str| fw.symbols[s];
    let (arena, callback, master) = (sym("jl_heap"), sym("callback"), sym("master"));
    let (history, wet) = (sym("dma_history"), sym("wet"));
    let boot = read(cpu, sym("exception_log") + 4);
    cpu.bus.write(history + 4, boot, 4).unwrap();
    cpu.bus.write(sym("bt_active_cookie"), 0x424c4506, 4).unwrap();
    cpu.bus.write(history + 8, 0, 4).unwrap();
    for (mode, words) in [(6,16), (5,32), (4,64), (3,128), (7,256)] {
        for banks in 0..4 {
            call(cpu, sym("reset_audio_epoch"), &[mode]);
            cpu.bus.write(sym("active_mode"), mode, 4).unwrap();
            cpu.bus.write(sym("heap_bytes"), 16*words, 4).unwrap();
            cpu.bus.write(0x12e00, ((banks&1)<<13) | ((banks&2)<<11), 4).unwrap();
            cpu.bus.write(master + 8, 1<<23, 4).unwrap();
            let rx = arena + (3-(banks&1))*4*words;
            let tx = arena + (1-(banks>>1))*4*words;
            for i in 0..4*words {
                let address = arena + 4*i;
                let sample = if (rx..rx+4*words).contains(&address) { 128 + 2*i } else { 0x718264 };
                cpu.bus.write(address,sample,4).unwrap();
            }
            for dir in [banks&1, 1-(banks&1)] {
                call(cpu, callback, &[dir, if dir==0 {rx} else {tx},4*words]);
            }
            for i in 0..4*words {
                let address = arena + 4*i;
                let expected = if (tx..tx+4*words).contains(&address) {
                    64 + (rx-arena+address-tx)/4
                } else if (rx..rx+4*words).contains(&address) {128 + 2*i} else {0x718264};
                assert_eq!(read(cpu,address),expected,"DMA mode {mode} banks {banks} word {i}");
            }
            assert_eq!(read(cpu,history+8),0);
        }
    }

    // Reproduce the observed out-of-block value at the pairing boundary.
    let words = 16;
    call(cpu, sym("reset_audio_epoch"), &[6]);
    cpu.bus.write(sym("active_mode"),6,4).unwrap();
    cpu.bus.write(sym("heap_bytes"),16*words,4).unwrap();
    cpu.bus.write(0x12e00,0x3000,4).unwrap();
    call(cpu,callback,&[1,arena,4*words]);
    let foreign = 0x01c73f88;
    let before = read(cpu,foreign);
    cpu.bus.write(sym("dma")+20,foreign,4).unwrap(); // pending[TX]
    call(cpu,callback,&[0,arena+8*words,4*words]);
    assert_eq!(read(cpu,foreign),before);
    assert_eq!(read(cpu,history+8),3);
    assert_eq!(read(cpu,history+16),foreign);

    let rx = arena+8*words;
    let dispatch = sym("m3_dma_transfer");
    let descriptor = read(cpu,sym("dma_window"));
    for (window, offered_tx, offered_words) in [(descriptor,foreign,words),
        (descriptor,arena,words+1), (descriptor^(1<<16),arena,words)] {
        cpu.bus.write(sym("dma_window"),window,4).unwrap();
        cpu.bus.write(history+8,0,4).unwrap();
        assert_eq!(call(cpu,dispatch,&[master,rx,offered_tx,offered_words]),0);
        assert_eq!(read(cpu,history+8),4);
    }
    cpu.bus.write(sym("dma_window"),descriptor,4).unwrap();
    cpu.bus.write(history+8,0,4).unwrap();
    // A different, internally consistent bank must not replace the original pair.
    assert_eq!(call(cpu,sym("dma_slice"),&[master,0,descriptor^0x10001]),0);
    assert_eq!(read(cpu,history+8),5);
    for offset in [1, words, u32::MAX-1] {
        cpu.bus.write(history+8,0,4).unwrap();
        assert_eq!(call(cpu,sym("dma_slice"),&[master,offset,descriptor]),0);
        assert_eq!(read(cpu,history+8),5);
    }
    for offset in [16,17] {
        cpu.bus.write(history+8,0,4).unwrap();
        cpu.bus.write(wet,arena,4).unwrap();
        cpu.bus.write(wet+4,16,4).unwrap();
        cpu.bus.write(wet+8,offset,4).unwrap();
        assert_eq!(call(cpu,dispatch,&[master,rx,arena,words]),0);
        assert_eq!(read(cpu,history+8),6);
    }
    cpu.bus.write(wet,0,4).unwrap();
    assert_eq!(read(cpu,arena),0);
    cpu.bus.write(sym("bt_active_cookie"),0,4).unwrap();
    println!("PASS physical callback, DMA8/16/32/64/128, all bank pairs and bounded rejection paths");
}

fn main() {
    let args: Vec<_> = env::args().skip(1).collect();
    assert!(
        args.len() == 3 || (args.len() == 4 && args[3] == "wifi-dma-off"),
        "expected ELF, Optimist VM extract, baseline|corrected and optional wifi-dma-off"
    );
    let wifi_dma_off = args.len() == 4;
    let firmware = Firmware::load(Path::new(&args[0])).unwrap();
    let symbol = |name: &str| {
        *firmware
            .symbols
            .get(name)
            .unwrap_or_else(|| panic!("missing ELF symbol {name}"))
    };
    let mut cpu = Cpu::new(firmware.bus().unwrap(), firmware.entry);
    // M9-07 disassembly: the two-byte branch to itself at the end of CRT startup.
    let idle_pc = symbol("_start") + 0x36;
    assert_eq!(cpu.bus.fetch(idle_pc).unwrap(), 0x9ff7);
    let vm = fs::read(&args[1]).unwrap();
    assert_eq!(&vm[0x2000..0x2004], b"\x55\xaa\xaa\x55");
    cpu.bus
        .restore_nor_sector(0xbd000, &vm[0x2000..0x3000])
        .unwrap();
    cpu.nested_irqs = true;
    run_to(&mut cpu, symbol("run"), 10_000_000); // after guards and CPU1 boot, before board-specific LCD init
    assert_eq!(cpu.bus.read(symbol("fm1_cpu1_on"), 1).unwrap(), 1);
    let top = symbol("fm1_cpu1_sstack_top");
    let low = symbol("fm1_cpu1_ustack") + 256;
    let expected_ssp_high = match args[2].as_str() {
        "baseline" => top - 1,
        "corrected" => top,
        _ => panic!("unknown limit expectation"),
    };
    assert_eq!(read(&cpu, 0x1eef2d8), expected_ssp_high);
    assert_eq!(read(&cpu, 0x1eef2dc), low);
    assert_eq!(read(&cpu, 0x1eef2e0), top - 1);
    assert_eq!(read(&cpu, 0x1eef2e4), low);
    assert_ne!(read(&cpu, 0x1eef2d0) & 8, 0);
    cpu.sr[11] |= 0x100;
    for session in 1..=2 {
        cpu.bus.ble_attach_central(Central::new(
            CentralConfig {
                active_scan: false,
                ..Default::default()
            },
            vec![Step::Scan(u32::MAX)],
        ));
        let staged = firmware.symbols.contains_key("bt_radio_prepare");
        let init = if staged {
            "bt_radio_prepare"
        } else {
            "bt_radio_start"
        };
        if wifi_dma_off {
            cpu.bus.start_mmio_trace(vec![(0x30f00, 0x30f1c)], false, 128);
        }
        let rc = call(&mut cpu, symbol(init), &[1, symbol("ota_fread")]);
        assert_eq!(rc, 0);
        if wifi_dma_off {
            let trace = cpu.bus.take_mmio_trace().unwrap();
            let writes: Vec<_> = trace.records.iter().filter(|e| e.write && !e.fault)
                .map(|e| (e.address, e.value)).collect();
            assert!(writes.iter().any(|&(address, value)| address == 0x30f00 && value != 0),
                "the real captured RF program must run before isolation");
            assert!(writes.ends_with(&[(0x30f04, 0xe00), (0x30f00, 0), (0x30f04, 0)]));
            assert!(!writes.iter().any(|&(address, _)| address >= 0x30f10),
                "no Wi-Fi transfer pointer or length may be armed");
            assert_eq!(read(&cpu, 0x30f00), 0);
            assert_eq!(read(&cpu, 0x30f04) & 0x37, 0);
            println!("PASS exact ELF: captured Wi-Fi DMA enables withdrawn before audio/Baseband");
        }
        if staged {
            assert_eq!(read(&cpu, symbol("radio")), 2); // RF owned, Baseband unclaimed.
            for irq in [29u32, 45] {
                assert_eq!(
                    read(&cpu, 0x1eef100 + 4 * (irq / 8)) & (1 << (4 * (irq % 8))),
                    0
                );
            }
            // Execute the linked audio slicing code after RF setup. The model
            // does not reproduce Black Box's ADC/IIS driver and analog coupling.
            if firmware.symbols.contains_key("m3_dma_transfer") {
                check_dma_windows(&mut cpu,&firmware);
            } else {
                let (master, arena) = (symbol("master"), symbol("jl_heap"));
                for words in [16u32, 32] {
                    for (offset, value) in [
                        (0, 50),
                        (4, 1 << 23),
                        (8, 1 << 23),
                        (12, 0),
                        (16, 0),
                        (20, 0),
                    ] {
                        cpu.bus.write(master + offset, value, 4).unwrap();
                    }
                    for i in 0..words {
                        cpu.bus.write(arena + 512 + 4 * i, 128, 4).unwrap();
                    }
                    cpu.bus.write(arena + 4 * words, 0x1badbeef, 4).unwrap();
                    call(
                        &mut cpu,
                        symbol("m3_transfer"),
                        &[master, arena + 512, arena, words],
                    );
                    assert_eq!(read(&cpu, arena + 4 * words), 0x1badbeef);
                    assert_eq!(read(&cpu, arena), 64);
                    assert_eq!(read(&cpu, arena + 4 * (words - 1)), 64);
                }
            }
            assert_eq!(read(&cpu, symbol("radio")), 2);
            assert_eq!(call(&mut cpu, symbol("bt_radio_activate"), &[]), 0);
            println!("PASS RF preparation, masked BLE IRQs, linked DMA8/16 audio blocks, Baseband activation");
        }
        assert_eq!(read(&cpu, 0x01c7feb4), symbol("isr_ble_event"));
        assert_eq!(read(&cpu, 0x01c7fe74), symbol("isr_ble_rx"));
        cpu.interrupts_enabled = true;
        cpu.sr[11] |= 0x300;
        let entries = cpu.irq_entries;
        let rx = cpu.bus.ble_engine().stats.rx_irqs;
        cpu.bus
            .start_mmio_trace(vec![(0x2802c, 0x2802c)], false, 128);
        wait_for(&mut cpu, idle_pc, |c| c.irq_entries > entries);
        assert_eq!(cpu.bus.ble_engine().stats.rx_irqs, rx);
        assert!(!cpu.bus.ble_central().unwrap().adv_reports().is_empty());

        cpu.bus.ble_attach_central(Central::new(
            Default::default(),
            vec![Step::Connect(Default::default())],
        ));
        wait_for(&mut cpu, idle_pc, |c| {
            c.bus.ble_central().unwrap().connected()
                && c.bus.ble_engine().stats.rx_irqs > rx
                && c.irq_entries > entries + 1
        });
        // IRQ45 can also consume a pending RX. Check the actual ACK instruction in each handler.
        let trace = cpu.bus.take_mmio_trace().unwrap();
        for (handler, offset, value) in [
            ("ble_wl82_event_irq", 0x2a, 1),
            ("ble_wl82_rx_irq", 0x36, 0x100),
        ] {
            let ack_pc = symbol(handler) + offset;
            assert!(
                trace.records.iter().any(|entry| entry.pc == ack_pc
                    && entry.write
                    && !entry.fault
                    && entry.value == value),
                "missing ACK from {handler} at {ack_pc:#010x}"
            );
        }
        assert_eq!(cpu.exception_entries, 0);
        if wifi_dma_off {
            assert_eq!(read(&cpu, 0x30f00), 0);
            assert_eq!(read(&cpu, 0x30f04) & 0x37, 0);
        }
        for (name, value) in [
            ("dma_head", 0x94bde712),
            ("dma_middle", 0x94bde712),
            ("dma_tail", !0x94bde712),
        ] {
            assert_eq!(read(&cpu, symbol(name)), value);
        }
        assert_eq!(cpu.bus.read(symbol("fm1_cpu1_on"), 1).unwrap(), 1);
        assert_eq!(read(&cpu, symbol("fm1_cpu1_fault")), 0);
        call(&mut cpu, symbol("bt_radio_stop"), &[]);
        for irq in [29u32, 45] {
            assert_eq!(
                read(&cpu, 0x1eef100 + 4 * (irq / 8)) & (1 << (4 * (irq % 8))),
                0
            );
        }
        println!("session {session}: IRQ45 before RX, peer connected, IRQ29, context restored, guards intact, both lines masked on stop");
    }
    if firmware.symbols.contains_key("exception_log") {
        check_journal(&mut cpu, &firmware);
    }
}
