// SPDX-License-Identifier: GPL-3.0-only
// Exercise GLITSCHMASCHINE through the M8 Flash loader, editor and LLP path.
static int test_glitschmaschine_host(const char *path)
{
    unsigned n = read_file(path,fx_transfer,sizeof fx_transfer);
    assert(!fx_validate(fx_transfer,n));
    memset(nor,0xff,sizeof nor);
    store_supported = require_drained = 1;
    assert(!llp_boot() && !store_mount());
    assert(!store_change(fx_u32(fx_transfer+12),fx_transfer,n,0));
    assert(!fx_install(fx_transfer,n,0,0));
    mode_is(8);
    FxInstance *inst = fx_live.slot[0];
    const uint8_t fields[] = {1,2,1,23,0,72,36,24,15,92,54,1,35,87};
    assert(inst->image[32] == sizeof fields);
    assert(!strcmp(fx_choice(inst->image,3,23),"768 1/1D"));
    for (unsigned i=0; i<sizeof fields; ++i)
        assert(!editor_action(ED_PARAM,(uint8_t[]){0,i,fields[i],0},4));
    assert(!llp_set_bpm(73));
    assert(!llp_save(0,1) && !llp_scene(1));
    assert(!fx_toggle(0) && !llp_save(0,0));
    assert(!llp_scene(0) && fx_live.enabled == 1);
    assert(!llp_save(0,0));
    assert(store_pause_audio() >= 0 && llp_boot());
    inst = fx_live.slot[0];
    assert(llp_packed(&llp_edit.slot[0]) && llfx_master_bpm(inst->value) == 73);
    for (unsigned i=0; i<sizeof fields; ++i) assert(fx_get(inst,i) == fields[i]);
    assert(fx_live.enabled == 1 && !llp_scene(1) && !fx_live.enabled);
    assert(!llp_scene(0) && fx_live.enabled == 1);
    puts("PASS GLITSCHMASCHINE in the M8 model: Flash install, DMA8, editor, preset recall, BPM and scenes");
    return 0;
}
