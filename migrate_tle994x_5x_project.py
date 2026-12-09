"""
=============================================================
TLE994x_5x PDL 0.10.0 -> 1.0.0 Migration Support Script
=============================================================
This script automates the migration of project files since tool-
internal migration is not possible due to renaming of devices and
changes in Device Configurator block hierarchy.

It supports:
1. Updating Device Configurator project files (e.g., `design.modus`).
2. Updating Keil project settings (e.g., `.uvprojx` and `.uvoptx` files).
3. Copying folder in the `RTE\Device` directory based on specific patterns.
4. Creating a backup of unmodified files with the file ending `.ori` before
   performing changes.

The script ensures consistency and reduces manual effort in project migration.
"""

import os
import re

modus_rules = [
    # Device name
    {
      "description": "Update the 'mpn' attribute in the <Device> tag.",
      "old_value": "(TLE99[4,5]4)-",
      "new_value": "\\1EQ",
      "regex": True
    },

    # Personality name
    {
      "description": "Update the fsu personality name",
      "old_value": "apfusa",
      "new_value": "fsu",
      "regex": True
    },

    # Personality hierarchy
    {
      "description": "Update the block scope of adc12, bdrv, gpt12, lintrx, linuart",
      "old_value": "\"(adc12|bdrv|gpt12|lintrx|linuart)(\\[\\d+\\])(?!\\.(adc12|bdrv|gpt12|lintrx|linuart))",
      "new_value": "\"\\1\\2.\\1\\2",
      "regex": True
    },

    # Signal names (after hierarchy was updated)
    {
      "description": "Update the adc12 anx[0] -> an_chx[0] signal names",
      "old_value": "<Port name=\"adc12\\[0\\]\\.adc12\\[0\\]\\.an(\\d{1,2})\\[0\\]\"",
      "new_value": "<Port name=\"adc12[0].adc12[0].ch\\1_an[0]\"",
      "regex": True
    },
    {
      "description": "Update the ccu7 cc7x[y] -> cc7xy[0] , cout7[x] -> cout7x[0] signal names",
      "old_value": "<Port name=\"ccu7\\[0\\]\\.ccu7\\[0\\]\\.(cc7|cout7)\\[(\\d)\\]\"",
      "new_value": "<Port name=\"ccu7[0].ccu7[0].\\1\\2[0]\"",
      "regex": True
    },
    {
      "description": "Update the ccu7 t12hr_mux_out[0] -> t12hr[0] signal name",
      "old_value": "<Port name=\"ccu7[0].ccu7[0].t12hr_mux_out[0]\"",
      "new_value": "<Port name=\"ccu7[0].ccu7[0].t12hr[0]\"",
      "regex": False
    },
    {
      "description": "Update the ccu7 t13hr_mux_out[0] -> t13hr[0] signal name",
      "old_value": "<Port name=\"ccu7[0].ccu7[0].t13hr_mux_out[0]\"",
      "new_value": "<Port name=\"ccu7[0].ccu7[0].t13hr[0]\"",
      "regex": False
    },
    {
      "description": "Update the ccu7 txhr_mux_out[0] + txhra[0] ->txhr[0] signal names",
      "old_value": "<Port name=\"ccu7\\[0\\]\\.ccu7\\[0\\]\\.t(14|15|16)(hr_mux_out|hra)\\[0\\]\"",
      "new_value": "<Port name=\"ccu7[0].ccu7[0].t\\1hr[0]\"",
      "regex": True
    },
    {
      "description": "Update the ccu7 ctrap_mux_out[0] -> ctrap[0] signal name",
      "old_value": "<Port name=\"ccu7[0].ccu7[0].ctrap_mux_out[0]\"",
      "new_value": "<Port name=\"ccu7[0].ccu7[0].ctrap[0]\"",
      "regex": False
    },
    {
      "description": "Update the ccu7 ccposx_mux_out[0] + cc7xin_mux_out[0] -> ccpos0[0]+ cc7xin[0] signal names",
      "old_value": "<Port name=\"ccu7\\[0\\]\\.ccu7\\[0\\]\\.(ccpos[012]|cc7[012]in)_mux_out\\[0\\]\"",
      "new_value": "<Port name=\"ccu7[0].ccu7[0].\\1[0]\"",
      "regex": True
    },
    {
      "description": "Update the gpt12 txin[y] -> txin[0], txeud[y] -> txeud[0] signal names",
      "old_value": "<Port name=\"gpt12\\[0\\]\\.gpt12\\[0\\]\\.t([23456])(in|eud)\\[\\d\\]\"",
      "new_value": "<Port name=\"gpt12[0].gpt12[0].t\\1\\2[0]\"",
      "regex": True
    },
    {
      "description": "Update the lintrx txdc -> txd[0] signal name",
      "old_value": "<Port name=\"lintrx[0].lintrx[0].txdc\"",
      "new_value": "<Port name=\"lintrx[0].lintrx[0].txd[0]\"",
      "regex": False
    },
    {
      "description": "Update the linuart rxdc + rxdd -> rxd[0] signal name",
      "old_value": "<Port name=\"linuart\\[0\\]\\.linuart\\[0\\]\\.rxd[cd]\\[0\\]\"",
      "new_value": "<Port name=\"linuart[0].linuart[0].rxd[0]\"",
      "regex": True
    },

    # Personality versions
    {
      "description": "Update adc12 version",
      "old_value": "<Personality template=\"motix_litix_adc12\" version=\"([123]\\.\\d)\">",
      "new_value": "<Personality template=\"motix_litix_adc12\" version=\"4.0\">",
      "regex": True
    },
    {
      "description": "Update bdrv version",
      "old_value": "<Personality template=\"motix_litix_bdrv\" version=\"([123]\\.\\d)\">",
      "new_value": "<Personality template=\"motix_litix_bdrv\" version=\"4.0\">",
      "regex": True
    },
    {
      "description": "Update gpt12 version",
      "old_value": "<Personality template=\"motix_litix_gpt12\" version=\"([12]\\.\\d)\">",
      "new_value": "<Personality template=\"motix_litix_gpt12\" version=\"3.0\">",
      "regex": True
    },
    {
      "description": "Update lintrx version",
      "old_value": "<Personality template=\"motix_litix_lintrx\" version=\"(1\\.\\d)\">",
      "new_value": "<Personality template=\"motix_litix_lintrx\" version=\"2.0\">",
      "regex": True
    },
    {
      "description": "Update linuart version",
      "old_value": "<Personality template=\"motix_litix_linuart\" version=\"(1\\.\\d)\">",
      "new_value": "<Personality template=\"motix_litix_linuart\" version=\"2.0\">",
      "regex": True
    },

    # Missing migration rules
    {
      "description": "Migrate CCU7 Ty clock selection",
      "old_value": "value=\"CCU7_T_CLK_CTRL_T1[23456]_CLK_SEL_",
      "new_value": "value=\"CCU7_T_CLK_CTRL_T1y_CLK_SEL_",
      "regex": True
    }
]

uvprojx_rules = [
    {
      "description": "Update the device name",
      "old_value": "(TLE99[4,5]4)-",
      "new_value": "\\1EQ",
      "regex": True
    },
    {
      "description": "Update the header file name",
      "old_value": "(tle99[4,5]4)_(\S+)\\.h",
      "new_value": "\\1eq\\2.h",
      "regex": True
    }
]

def apply_rules_to_string(file_content, rules):
    """Apply search and replace rules to a string."""

    for rule in rules:
        old_value = rule['old_value']
        new_value = rule['new_value']
        use_regex = rule['regex']

        if use_regex:
            # Apply regex replacement with support for capture groups
            file_content = re.sub(old_value, new_value, file_content)
        else:
            # Apply direct replacement
            file_content = file_content.replace(old_value, new_value)

    return file_content

def process_file(input_file, output_file, rules):
    """Process a single file and save the converted content to the output file."""

    with open(input_file, 'r', encoding='utf-8') as file:
        file_content = file.read()

    updated_content = apply_rules_to_string(file_content, rules)

    if updated_content != file_content:
        # Create a backup of the original file
        backup_file = f"{input_file}.ori"
        with open(backup_file, 'w', encoding='utf-8') as backup:
            backup.write(file_content)
        print(f"\nBackup created: {backup_file}")

        print(f"{input_file} updated:")
        old_lines = file_content.splitlines()
        new_lines = updated_content.splitlines()
        for old_line, new_line in zip(old_lines, new_lines):
            if old_line != new_line:
                print(f"Line {old_lines.index(old_line) + 1}:")
                print(f"Old: {old_line}\nNew: {new_line}")

        with open(output_file, 'w', encoding='utf-8') as file:
            file.write(updated_content)

        return True

    else:
        print(f"\nNo update necessary: {input_file}")
        return False

def get_user_selection(script_dir):
    """Get user selection for processing files based on their existence."""

    print("=============================================================")
    print("TLE994x_5x PDL 0.10.0 -> 1.0.0 Migration Support Script")
    print("=============================================================")
    print("This script automates the migration of project files since tool-")
    print("internal migration is not possible due to renaming of devices and")
    print("changes in Device Configurator block hierarchy.")
    print("")
    print("Note: A backup of unmodified files with the file ending `.ori` will")
    print("be created before any changes are applied.")
    print("")
    print("Options:")
    print("  [1] Update Device Configurator project files (e.g., `design.modus`).")
    print("  [2] Update Keil project settings (e.g., `.uvprojx`/`.uvoptx` files).")
    print("")

    modus_input_file_path = os.path.join(script_dir, 'config', 'design.modus')
    uvprojx_input_file_exists = any(f.endswith('.uvprojx') for f in os.listdir(script_dir))
    uvoptx_input_file_exists = any(f.endswith('.uvoptx') for f in os.listdir(script_dir))
    rte_device_folder = os.path.join(script_dir, 'RTE', 'Device')

    process_modus = False
    process_uvprojx_uvoptx = False

    if os.path.exists(modus_input_file_path):
        print("[1] Device Configurator project file found: config/design.modus")
        print("    - This will update attributes, signal names, and versions.")
        process_modus = input("    Do you want to update Device Configurator project settings?\n    [y]es/[n]o: ").strip().lower() in ['yes', 'y']
        if not process_modus:
            print("    Skipping update for Device Configurator project file.")
    else:
        print("[1] Device Configurator project file not found. Skipping update.")

    print("")
    if uvprojx_input_file_exists or uvoptx_input_file_exists:
        print("[2] Keil project files found (*.uvprojx / *.uvoptx)")
        print("    - This will update device names and header file names.")
        if os.path.exists(rte_device_folder):
            print("    RTE/Device folder found.")
            print("    - This will copy the device subfolder to match the renamed devices,")
            print("      i.e replace \"-\" with \"EQ\".")
        process_uvprojx_uvoptx = input("    Do you want to update Keil project settings?\n    [y]es/[n]o: "
                                       ).strip().lower() in ['yes', 'y']
        if not process_uvprojx_uvoptx:
            print("    Skipping update for Keil project settings.")
    else:
        print("[2] Keil project files not found. Skipping update.")

    print("")

    return process_modus, process_uvprojx_uvoptx

def main():
    script_dir = os.path.dirname(os.path.abspath(__file__))

    process_modus, process_uvprojx_uvoptx = get_user_selection(script_dir)
    updated_modus = False

    if process_modus:
        modus_input_file = os.path.join(script_dir, 'config', 'design.modus')
        modus_output_file = os.path.join(script_dir, 'config', 'design.modus')
        if os.path.exists(modus_input_file):
            updated_modus = process_file(modus_input_file, modus_output_file, modus_rules)

    if process_uvprojx_uvoptx:
        uvprojx_input_file = next((f for f in os.listdir(script_dir) if f.endswith('.uvprojx')), None)
        if uvprojx_input_file is not None:
            uvprojx_input_file = os.path.join(script_dir, uvprojx_input_file)
            uvprojx_output_file = uvprojx_input_file
            process_file(uvprojx_input_file, uvprojx_output_file, uvprojx_rules)

        uvoptx_input_file = next((f for f in os.listdir(script_dir) if f.endswith('.uvoptx')), None)
        if uvoptx_input_file is not None:
            uvoptx_input_file = os.path.join(script_dir, uvoptx_input_file)
            uvoptx_output_file = uvoptx_input_file
            process_file(uvoptx_input_file, uvoptx_output_file, uvprojx_rules)

        rte_device_folder = os.path.join(script_dir, 'RTE', 'Device')
        if os.path.exists(rte_device_folder):
            for folder_name in os.listdir(rte_device_folder):
                if re.match(r"TLE99[54][54]-[AW]40", folder_name):
                    old_folder_path = os.path.join(rte_device_folder, folder_name)
                    new_folder_name = re.sub(r"-([AW]40)", "EQ\\1", folder_name)
                    new_folder_path = os.path.join(rte_device_folder, new_folder_name)
                    if not os.path.exists(new_folder_path):
                        import shutil
                        shutil.copytree(old_folder_path, new_folder_path)
                        print(f"\nCopied folder: {old_folder_path} -> {new_folder_path}")
                    else:
                        print(f"\nDestination folder already exists: {new_folder_path}")

    if updated_modus:
        print("")
        print("=========================================================================")
        print("Please run Device Configurator and perform available personality updates!")
        print("See task list in Device Configurator or")
        print("select \"Update all Personalities\" from File menu.")
        print("=========================================================================")

if __name__ == '__main__':
    main()
    input("\nPress Enter to close...")
