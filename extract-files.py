#!/usr/bin/env -S PYTHONPATH=../../../tools/extract-utils python3
#
# SPDX-FileCopyrightText: 2024 The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#

import extract_utils.tools
from extract_utils.fixups_blob import (
    blob_fixup,
    blob_fixups_user_type,
)
from extract_utils.fixups_lib import (
    lib_fixup_remove,
    lib_fixups,
    lib_fixups_user_type,
)
from extract_utils.main import (
    ExtractUtils,
    ExtractUtilsModule,
)

namespace_imports = [
    'device/xiaomi/sm8650-common',
    'hardware/qcom-caf/wlan',
    'hardware/qcom-caf/sm8650',
    'hardware/xiaomi',
    'vendor/qcom/opensource/commonsys-intf/display',
    'vendor/qcom/opensource/dataservices',
]

def lib_fixup_vendor_suffix(lib: str, partition: str, *args, **kwargs):
    return f'{lib}-{partition}' if partition == 'vendor' else None

lib_fixups: lib_fixups_user_type = {
    **lib_fixups,
    (
        'vendor.qti.diaghal@1.0',
        'vendor.qti.imsrtpservice@3.0',
        'vendor.qti.imsrtpservice@3.1',
        'vendor.qti.ImsRtpService-V1-ndk'
    ): lib_fixup_vendor_suffix,
    (
        'android.hardware.graphics.allocator-V1-ndk',
        'android.hardware.graphics.composer3-V2-ndk',
        'vendor.qti.hardware.display.composer3-V1-ndk',
    ): lib_fixup_remove,
}

blob_fixups: blob_fixups_user_type = {
    'vendor/bin/init.kernel.post_boot-pineapple_default_2_3_2_1.sh': blob_fixup()
        # Keep the different frequency floors used by early silicon.
        .regex_replace(
            r'(?m)^(else\n[ \t]+echo )\d+( > /sys/devices/system/cpu/cpufreq/policy0/scaling_min_freq\n'
            r'[ \t]+echo )\d+( > /sys/devices/system/cpu/cpufreq/policy2/scaling_min_freq\n'
            r'[ \t]+echo \d+ > /sys/devices/system/cpu/cpufreq/policy5/scaling_min_freq\n'
            r'[ \t]+echo )\d+( > /sys/devices/system/cpu/cpufreq/policy7/scaling_min_freq\nfi$)',
            r'\g<1>0\g<2>0\g<3>0\g<4>',
        )
        .regex_replace(
            r'(?m)^([ \t]*echo )0( > /sys/devices/system/cpu/cpufreq/policy0/walt/up_rate_limit_us)$',
            r'\g<1>500\g<2>',
        ),
    'vendor/etc/init/hw/init.qcom.rc': blob_fixup()
        .regex_replace(r'(?m)^    #Create PERFD deamon related dirs\n(?:^    [^\n]*/data/vendor/perfd[^\n]*\n)+\n', '')
        .regex_replace(r'(?m)^    #Create IOP  deamon related dirs\n^    mkdir /data/vendor/iop[^\n]*\n\n', '')
        .regex_replace(
            r'(?m)^on property:persist\.sys\.miui_resolution=\*\n'
            r'    setprop vendor\.display\.mixer_resolution \$\{persist\.sys\.miui_resolution\}\n\n',
            '',
        )
        .regex_replace(
            r'(?m)^    setprop vendor\.display\.mixer_resolution \$\{persist\.sys\.miui_resolution\}\n',
            '',
        ),
    'vendor/etc/public.libraries.txt': blob_fixup()
        .regex_replace(r'(?m)^libqti-perfd-client\.so\n', ''),
    (
        'odm/etc/audio/sku_pineapple_qssi/audio_policy_configuration.xml',
        'vendor/etc/audio/sku_pineapple/audio_policy_configuration.xml',
    ): blob_fixup()
        .regex_replace(
            r'(?m)^([ \t]*encodedFormats="[^"\n]*?) AUDIO_FORMAT_LHDC\b',
            r'\1',
        )
        .regex_replace(
            r'href="/vendor/etc/bluetooth_qti_hearing_aid_audio_policy_configuration\.xml"',
            'href="/vendor/etc/bluetooth_qti_audio_policy_configuration.xml"',
        ),
    'odm/etc/usecaseKvManager.xml': blob_fixup()
        .regex_replace(
            r'(?m)^[ \t]*<keys_and_values CodecFormat="CODEC_TYPE_LHDC"[^>]*>\r?\n'
            r'(?:[ \t]*(?:<!--[^\n]*-->|<graph_kv [^>]+/>)\r?\n)+'
            r'[ \t]*</keys_and_values>\r?\n',
            '',
        )
        .regex_replace(r'(CodecFormat="[^"]+),CODEC_TYPE_LHDC(?=[,"])', r'\1'),
    (
        'vendor/bin/hw/vendor.qti.media.c2@1.0-service',
        'vendor/bin/hw/vendor.dolby.media.c2@1.0-service',
        'vendor/bin/hw/vendor.qti.media.c2audio@1.0-service'
    ): blob_fixup()
        .add_needed('libshim.so'),
    (
        'vendor/etc/media_codecs_pinaepple.xml', 
        'vendor/etc/media_codecs_pinaepple_vendor.xml'
    ): blob_fixup()
        .regex_replace('.*media_codecs_(google_audio|google_c2|google_telephony|google_video|vendor_audio).*\n', ''),
    'vendor/lib64/vendor.libdpmframework.so': blob_fixup()
        .add_needed('libhidlbase_shim.so')
        .add_needed('libbinder_shim.so'),
    (
        'vendor/lib64/libqcc_sdk.so', 
        'vendor/lib64/libqms_xiaomi.so',
        'vendor/lib64/libqms_client.so',
        'vendor/lib64/libcne.so',
        'vendor/bin/qcc-vendor',
        'vendor/bin/xtra-daemon',
        'vendor/bin/qms',
        'vendor/bin/cnd',
    ): blob_fixup()
        .add_needed('libbinder_shim.so'),
    (
        'odm/lib64/libaudioroute_ext.so',
        'vendor/lib64/libar-pal.so',
    ): blob_fixup()
        .replace_needed('libaudioroute.so', 'libaudioroute-v34.so'),
    (
        'vendor/lib64/libdlbdsservice.so',
        'vendor/lib64/libdlbpreg.so',
        'vendor/lib64/soundfx/libdlbvol.so',
        'vendor/lib64/soundfx/libhwdap.so',
    ): blob_fixup()
        .add_needed('libstagefright_foundation-v33.so'),
    'vendor/lib64/libqcodec2_core.so': blob_fixup()
        .add_needed('libcodec2_shim.so'),
    (
        'odm/lib64/hw/displayfeature.default.so',
        'vendor/lib64/libsnapdragoncolor-manager.so',
        'vendor/lib64/libdpps.so',
    ): blob_fixup()
        .replace_needed('libtinyxml2.so', 'libtinyxml2-v34.so'),
    (
        'vendor/lib64/libVoiceSdk.so',
        'vendor/lib64/libcapiv2uvvendor.so',
        'vendor/lib64/liblistensoundmodel2vendor.so',
    ): blob_fixup()
        .replace_needed('libtensorflowlite_c.so', 'libtensorflowlite_c_vendor.so'),
    'system_ext/etc/init/qspa_system.rc': blob_fixup()
        .regex_replace(r'\$\{ro\.boot\.vendor\.qspa:-default\}', 'default'),
}  # fmt: skip

module = ExtractUtilsModule(
    'sm8650-common',
    'xiaomi',
    blob_fixups=blob_fixups,
    lib_fixups=lib_fixups,
    namespace_imports=namespace_imports,
    check_elf=True,
)

if __name__ == '__main__':
    utils = ExtractUtils.device(module)
    utils.run()
