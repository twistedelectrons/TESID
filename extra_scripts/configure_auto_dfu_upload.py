Import("env")

from os.path import join


project_dir = env.subst("$PROJECT_DIR")
python_exe = env.subst("$PYTHONEXE")
dfu_util = join(env.PioPlatform().get_package_dir("tool-dfuutil"), "bin", "dfu-util")
runner = join(project_dir, "extra_scripts", "run_auto_dfu_upload.py")
hwid = env.BoardConfig().get("build.hwids", [["0x0483", "0x5740"]])[0]

env.Replace(
    UPLOADCMD='"%s" "%s" "%s" "${SOURCE.get_abspath()}" "%s" "%s"'
    % (python_exe, runner, dfu_util, hwid[0], hwid[1])
)
