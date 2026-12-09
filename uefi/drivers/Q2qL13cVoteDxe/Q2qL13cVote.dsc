## @file
#  Standalone build of Q2qL13cSetDxe + Q2qL13cVoteDxe (2026-12-09, eSIM): own OUTPUT_DIRECTORY, does not touch the q2q FD build.
#  SPDX-License-Identifier: BSD-2-Clause-Patent
##
[Defines]
  PLATFORM_NAME                  = Q2qL13cVote
  PLATFORM_GUID                  = 7a3c5e91-2d48-4b6f-8e17-c09f4a2b6d35
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010006
  OUTPUT_DIRECTORY               = Build/Q2qL13cVote
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = RELEASE
  SKUID_IDENTIFIER               = DEFAULT

!include MdePkg/MdeLibs.dsc.inc

[LibraryClasses.common]
  UefiDriverEntryPoint|MdePkg/Library/UefiDriverEntryPoint/UefiDriverEntryPoint.inf
  UefiBootServicesTableLib|MdePkg/Library/UefiBootServicesTableLib/UefiBootServicesTableLib.inf
  UefiRuntimeServicesTableLib|MdePkg/Library/UefiRuntimeServicesTableLib/UefiRuntimeServicesTableLib.inf
  DebugLib|MdePkg/Library/BaseDebugLibNull/BaseDebugLibNull.inf
  DebugPrintErrorLevelLib|MdePkg/Library/BaseDebugPrintErrorLevelLib/BaseDebugPrintErrorLevelLib.inf
  PcdLib|MdePkg/Library/BasePcdLibNull/BasePcdLibNull.inf
  BaseLib|MdePkg/Library/BaseLib/BaseLib.inf
  BaseMemoryLib|MdePkg/Library/BaseMemoryLib/BaseMemoryLib.inf
  IoLib|MdePkg/Library/BaseIoLibIntrinsic/BaseIoLibIntrinsic.inf
  MemoryAllocationLib|MdePkg/Library/UefiMemoryAllocationLib/UefiMemoryAllocationLib.inf

[Components]
  q2qPkg/Drivers/Q2qL13cVoteDxe/Q2qL13cSetDxe.inf
  q2qPkg/Drivers/Q2qL13cVoteDxe/Q2qL13cVoteDxe.inf
  q2qPkg/Drivers/Q2qL13cVoteDxe/Q2qL13cVenDxe.inf
  q2qPkg/Drivers/Q2qL13cVoteDxe/Q2qL13cVen20Dxe.inf
