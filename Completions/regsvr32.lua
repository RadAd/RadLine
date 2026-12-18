-- regsvr32: DLLs
command_fn["regsvr32.exe"] = FindPotentialDlls
command_options["regsvr32.exe"] = { "/u", "/s", "/i", "/n" }
