import os
import re
from pathlib import Path

import Utils

VULKAN_SDK = os.environ.get('VULKAN_SDK')
VULKAN_SDK_INSTALLER_URL = 'https://sdk.lunarg.com/sdk/download/1.4.341.1/windows/vulkansdk-windows-X64-1.4.341.1.exe'
UGE_VULKAN_VERSION = '1.4.341.1'
VULKAN_SDK_PATH = 'Uge/thirdparty/VulkanSDK'
VULKAN_SDK_EXE_PATH = 'Uge/thirdparty/VulkanSDK/VulkanSDK.exe'

def InstallVulkanSDK():
    if not Path(VULKAN_SDK_PATH).is_dir():
        os.mkdir(VULKAN_SDK_PATH)

    print('Downloading {} to {}'.format(VULKAN_SDK_INSTALLER_URL, VULKAN_SDK_EXE_PATH))
    Utils.DownloadFile(VULKAN_SDK_INSTALLER_URL, VULKAN_SDK_EXE_PATH)
    print("Done!")
    print("Running Vulkan SDK installer...")
    os.startfile(os.path.abspath(VULKAN_SDK_EXE_PATH))
    print("Re-run this script after installation")

def InstallVulkanPrompt():
    print("Would you like to install the Vulkan SDK?")
    install = Utils.YesOrNo()
    if (install):
        InstallVulkanSDK()
        quit()

def InstalledVersion():
    # Reads the version from the SDK's own header, so the SDK can be in a folder with any name.
    # The header leaves out the last number: SDK 1.4.341.1 gives '1.4.341'.
    # Returns None if VULKAN_SDK isn't set or doesn't lead to an SDK.
    if VULKAN_SDK is None:
        return None

    try:
        header = Path(VULKAN_SDK, 'Include', 'vulkan', 'vulkan_core.h').read_text(encoding='utf-8')
    except OSError:
        return None

    majorMinor = re.search(r'#define VK_HEADER_VERSION_COMPLETE .*?(\d+), (\d+), VK_HEADER_VERSION\)', header)
    patch = re.search(r'#define VK_HEADER_VERSION (\d+)', header)
    if majorMinor is None or patch is None:
        return None
    return f"{majorMinor[1]}.{majorMinor[2]}.{patch[1]}"

def CheckVulkanSDK():
    version = InstalledVersion()
    if (version is None):
        if (VULKAN_SDK is None):
            print("You don't have the Vulkan SDK installed!")
        else:
            print(f"VULKAN_SDK is set to {VULKAN_SDK}, but there is no Vulkan SDK there!")
        InstallVulkanPrompt()
        return False
    elif (not UGE_VULKAN_VERSION.startswith(version + '.')):
        print(f"Located Vulkan SDK {version} at {VULKAN_SDK}")
        print(f"You don't have the correct Vulkan SDK version! (Uge requires {UGE_VULKAN_VERSION})")
        InstallVulkanPrompt()
        return False
    
    print(f"Correct Vulkan SDK located at {VULKAN_SDK}")
    return True
