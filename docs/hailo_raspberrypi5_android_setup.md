# How to use Hailo-8 with Raspberry Pi5 running Android

## Tested version
- Android 16 (KonstaKANG AOSP16)
- HailoRT 4.23.0 (HailoRT 4.xx is for Hailo-8, HailoRT 5.xx is for Hailo-10H)
- Ubuntu 22 host system (for the build)

## Android image installation
Follow [KonstaKANG instructions](https://konstakang.com/devices/rpi5/AOSP16/) to install Android 16 on your Raspberry Pi5.

- Download and extract the prebuilt image.
- Burn the image to an SD card. You can use the Raspberry Pi5 Imager for this step.
- Boot your Raspberry Pi5 and verify that it works. The first boot may take a few minutes.


## Add Hailo driver to Raspberry Pi 5 kernel
The software components necessary to support Hailo AI accelerators are the Hailo PCIe driver and the HailoRT library.
Ideally, both software components should be added to the Android build. However, for sake of testing, we will compile them separately and add them to the prebuilt Android image.

In this step, we are going to recompile the Linux kernel with support to the HailoRT PCIe driver, and we will replace the original kernel present in the prebuilt image.

### Download the linux kernel for the AOSP16 release

Follow these [GitHub instructions](https://github.com/raspberry-vanilla/android_kernel_manifest/tree/android-16.0?tab=readme-ov-file) to set up the kernel compilation environment. We recommend running the kernel compilation once to make sure it succeeds without errors.

### Download and modify the HailoRT PCIe driver

Clone the driver's repo and check out the v4.23.0 tag:
```
git clone https://github.com/hailo-ai/hailort-drivers.git
cd hailort-drivers
git checkout v4.23.0
```

Copy the driver folder into *android_kernel_manifest/common/drivers/*. In this example, we renamed it as hailo_pci, which is the usual name used for the driver element.
```
cp -r hailort-drivers/ <ANDROID_KERNEL_MANIFEST_PATH>/common/drivers/hailo_pci
```

Create the Kconfig file in the *hailo_pci/linux/pcie/* folder, for example:

```
# drivers/hailo_pci/linux/pcie/Kconfig
config HAILO_PCI
    tristate "Hailo PCIe device driver"
    depends on PCI
    default n
    help
      This driver enables communication with Hailo AI accelerator devices over PCIe.

      The module will be called hailo_pci.
```

#### Automatic modification
You can use the provided **hailort_4_23_aosp16.patch** to patch the HailoRT 4.23.0 driver.

- Move to *<ANDROID_KERNEL_MANIFEST_PATH>/common/drivers/hailo_pci*
- Apply the patch (change the path according to the location of the file in your system)
  ```
  git apply hailort_4_23_aosp16.patch
  ``` 


#### Manual modifications
> **ℹ️ Info:**: Follow the steps below only if you have not applied the **hailort_4_23_aosp16.patch**. Otherwise, move to the next section.

In Kbuild, replace the following line:
```
# obj-m := hailo_pci.o  # removed
obj-$(CONFIG_HAILO_PCI) := hailo_pci.o  # added
```

Overwrite also the Makefile with the content of Kbuild. This may not be necessary if the build is properly configured, but in this case we do it to avoid ambiguity.
```
cd <ANDROID_KERNEL_MANIFEST_PATH>/common/drivers/hailo_pci/linux/pcie/
cp Kbuild Makefile
```

For HailoRT 4.23.0, a small patch is also required in **memory.c**
```
mmap_read_lock(current->mm);  # added
vma = find_vma(current->mm, addr_or_fd);
mmap_read_unlock(current->mm);  # added
```


### Add Hailo driver to Linux kernel

To add the driver to the Linux kernel, you have to:

- Download the firmware and copy it into the vendor/firmware folder, in order to include it into the image.
- Modify the kernel defconfig to build the driver


For the firmware, please run the download script in the Hailo driver folder:
```
chmod +x download_firmware.sh
./download_firmware.sh
```
Then, copy the firmware to the proprietary vendor firmware folder (in this case, we also renamed it):
```
mkdir -p <ANDROID_KERNEL_MANIFEST_PATH>/vendor/brcm/rpi5/proprietary/vendor/firmware/hailo/
cp hailo8_fw.4.23.0.bin <ANDROID_KERNEL_MANIFEST_PATH>/vendor/brcm/rpi5/proprietary/vendor/firmware/hailo/hailo8_fw.bin
```


You can include Hailo PCIe driver in the AOSP16 kernel image using the provided **linux_kernel_common_aosp16.patch**

- Move to <ANDROID_KERNEL_MANIFEST_PATH>/common/
- Apply the patch (change the path according to the location of the file in your system)
  ```
  git apply linux_kernel_common_aosp16.patch
  ``` 


> **ℹ️ Info:**: Follow the steps below only if you have not applied the **linux_kernel_common_aosp16.patch**. Otherwise, move to the next section.

Alternatively, you can apply the following modifications manually:
- In *arch/arm64/configs/android_rpi5_defconfig*, add a new definition:
  ```
  CONFIG_HAILO_PCI=y
  ```
  In the same file, you also have to modify the *CONFIG_EXTRA_FIRMWARE* in the following way, to specify the Hailo-8 FW location:
  ```
  CONFIG_EXTRA_FIRMWARE="regulatory.db regulatory.db.p7s brcm/BCM4345C0.hcd brcm/brcmfmac43455-sdio.bin brcm/brcmfmac43455-sdio.clm_blob brcm/brcmfmac43455-sdio.txt hailo/hailo8_fw.bin
  ```
- In *drivers/Kconfig*, add this line to include the hailo_pci Kconfig:
  ```
  source "drivers/hailo_pci/linux/pcie/Kconfig"
  ```
- In *drivers/Makefile*, include the following line:
  ```
  obj-$(CONFIG_HAILO_PCI)		+= hailo_pci/linux/pcie/
  ```

### Run the build
Rebuild the kernel with the following command:
```
tools/bazel build --config=fast --config=stamp //common:rpi5
```

Verify that the *vmlinux* contains Hailo symbols:
```
nm out/cache/last_build/common/vmlinux | grep hailo
```

You should get many references to Hailo functions. This helps us understand if the driver has been included correctly. 

### Replace the original Image
Locate where the **Image** file has been generated - typically in a subfolder of the *out* or *bazel-out* folders. You can now replace the *Image* file in the *boot* partition of your SD card with the newly generated Image file. Simply insert the SD card in your laptop / workstation and overwrite the *Image* file with the new one.

### Boot the device
Power up your Raspberry Pi5 to verify that it still boots correctly.

## Cross-compile HailoRT
Once the driver has been included in the image, we can focus on building HailoRT - Hailo runtime library.
For the sake of this test, we will cross-compile the Hailo RT library using Android NDK.


### Download and set up the Android NDK
Follow the [Android NDK download instructions](https://developer.android.com/ndk/downloads) to download and set up the Android NDK.

### Download and compile HailoRT
You can download HailoRT from the [HailoRT GitHub page](https://github.com/hailo-ai/hailort/tree/v4.23.0)
```
git clone https://github.com/hailo-ai/hailort.git
```

Check out the correct tag:
```
cd hailort
git checkout v4.23.0
```

Set up the following environment variables (change the NDK version according to the one you are using):
```
export ANDROID_ABI="arm64-v8a"
export ANDROID_PLATFORM="android-31"
export ANDROID_TOOLCHAIN=<YOUR_NDK_PATH>/android-ndk-r26d-linux/android-ndk-r26d/build/cmake/android.toolchain.cmake
```

Cross-compile HailoRT using **cmake**:
```
mkdir build
cd build
cmake -DCMAKE_TOOLCHAIN_FILE=$ANDROID_TOOLCHAIN -DANDROID_ABI=$ANDROID_ABI -DANDROID_PLATFORM=$ANDROID_PLATFORM -DCMAKE_INSTALL_PREFIX=../install/ ..
make -j4
make install
```

Results will be available in the **install** folder.

### Load HailoRT libraries and binaries to the Raspberry Pi5

Connect a mouse and an Ethernet cable to the Pi (or use WiFi). Under System / Raspberry Pi Settings, enable the ADB over network.
The Raspberry will also show the IP assigned to itself.  

On your host PC, connect to the device via ADB:

```
adb connect <RPI_IP_ADDRESS>:5555
```

Set root mode and verify you can access the device:
```
adb root
adb devices
adb shell
```

Remount the filesystem in read-write mode:
```
adb remount
```

Load *hailortcli* and HailoRT library to the device:
```
adb push install/bin/hailortcli /system/bin 
adb push install/lib/libhailort.so /system/lib64
```


### Verify the integration

Run a few commands to verify the integration. On your Pi:

```
hailortcli scan

Hailo Devices:
[-] Device: 0001:01:00.0
```


```
hailortcli fw-control identify

Executing on device: 0001:01:00.0
Identifying board
Control Protocol Version: 2
Firmware Version: 4.23.0 (release,app,extended context switch buffer)
Logger Version: 0
Board Name: Hailo-8
Device Architecture: HAILO8
```


Download a model from the Hailo Model Zoo and load it to the device. We use Model Zoo v2.17.0, which is compatible with HailoRT 4.23.0.
On your host:
```
wget https://hailo-model-zoo.s3.eu-west-2.amazonaws.com/ModelZoo/Compiled/v2.17.0/hailo8/yolov5m_wo_spp.hef
adb push yolov5m_wo_spp.hef /data/local/tmp/
```

On your Pi:
```
cd /data/local/tmp
hailortcli run yolov5m_wo_spp.hef
                                                                                                                                                                                                                          
Running streaming inference (yolov5m_wo_spp.hef):
  Transform data: true
    Type:      auto
    Quantized: true
Network yolov5m_wo_spp/yolov5m_wo_spp: 100% | 575 | FPS: 114.85 | ETA: 00:00:00
> Inference result:
 Network group: yolov5m_wo_spp
    Frames count: 575
    FPS: 114.85
    Send Rate: 1129.05 Mbit/s
    Recv Rate: 1986.86 Mbit/s

```


## (Recommended) Set PCIe to Gen 3.0


It is proven that the Raspberry Pi AI HAT+ supports PCIe Gen 3.0. Therefore, to have a better bandwidth towards the Hailo-8, we can set the PCIe link to Gen 3.0 speed. 
This can be done by setting the following in the **config.txt** file, available in the **boot** partition. Simply edit the text file after inserting the SD card into your host PC. Add the following lines:

```
dtparam=pciex1
dtparam=pciex1_gen=3
```

Reboot your Raspberry Pi and verify the new PCIe link speed:
```
rpi5:/ # hailortcli scan                                                                                                                                                                                                                                                                 
Hailo Devices:
[-] Device: 0001:01:00.0

cat /sys/bus/pci/devices/0001\:01\:00.0/current_link_speed

8.0 GT/s PCIe
```


Then, run inference again:
```
cd /data/local/tmp
hailortcli run yolov5m_wo_spp.hef

Running streaming inference (yolov5m_wo_spp.hef):
  Transform data: true
    Type:      auto
    Quantized: true
Network yolov5m_wo_spp/yolov5m_wo_spp: 100% | 1134 | FPS: 226.51 | ETA: 00:00:00
> Inference result:
 Network group: yolov5m_wo_spp
    Frames count: 1134
    FPS: 226.52
    Send Rate: 2226.77 Mbit/s
    Recv Rate: 3918.59 Mbit/s
```

As you can see, the throughput increased when moving from PCIe Gen2.0 x1 lane (5 GT/s) to PCIe Gen 3.0 x1 lane (8 GT/s).


## Permissions to access the Hailo-8 from the APK

When trying to run inference on the Hailo-8 (/dev/hailo0) from an APK, the following error may occur:

```
Permission denied / errno=13
```

There a are two possible ways to solce the issue

#### Temporary workaround

You can give temporary permissions to the device in this way. Permissions will be reset at the next boot.

```
adb shell
su
chmod 666 /dev/hailo0​
```

#### Permanent solution

To give permanent permissions, you will have to modify the **ueventd.rc** file:

First, run ADB as root, and remount the partitions.
```
adb root​
adb remount​
```
​
Then, access the device and find the *ueventd.rc* file:​

```
adb shell
ls -1 /vendor/etc/ueventd*.rc /vendor/ueventd*.rc /odm/etc/ueventd*.rc 2>/dev/null'

Output:
/vendor/etc/ueventd.konstakang.rc​
/vendor/etc/ueventd.rc​
```

Create a backup copy of the original file:
```
cp /vendor/etc/ueventd.rc /vendor/etc/ueventd.rc.bak.$(date +%Y%m%d%H%M%S)'
```

Set the permissions:
```
grep -q "^/dev/hailo0 " /vendor/etc/ueventd.rc || echo "/dev/hailo0 0666 root root" >> /vendor/etc/ueventd.rc​
```

Check that the modifications were applied to the file:
```
tail -n 5 /vendor/etc/ueventd.rc​
```
​
Confirm that the permissions are persistent:​
```
adb reboot​
adb shell
ls -l /dev/hailo0'
```
