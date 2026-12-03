# Q2qBcd.ps1 - BCD values the q2q port needs, for a store FILE (offline, the phone ESP seen from a PC) or the system store (first boot).
# Dot-source it, then:  Set-Q2qBcd -StoreFile <path>|'' -PfnRanges @('84A00:85200','9B800:9DD00')
# Same mechanism as scripts/q2q_bcd_badmemory.py `persist` (bcdedit for the plain values, the WMI BCD provider for the PFN list, which
# is too long for a command line). Values: the phone's {default} entry on 2026-11-26 (backups/bcd-badmemory-20261126T170131Z).
function Set-Q2qBcd {
    param([string]$StoreFile = '', [string[]]$PfnRanges = @())
    $out = @()
    $bcdedit = Join-Path $env:SystemRoot 'System32\bcdedit.exe'
    $pre = @(); if ($StoreFile) { $pre = @('/store', $StoreFile) }
    $enum = (& $bcdedit @pre /enum '{default}' /v 2>&1 | Out-String)
    if ($LASTEXITCODE -ne 0 -or $enum -notmatch '(?im)^\S+\s+(\{[0-9a-f-]{36}\})\s*$') { throw "bcdedit cannot read {default}: $enum" }
    $guid = $matches[1]
    foreach ($kv in @(@('testsigning', 'on'), @('nointegritychecks', 'on'), @('recoveryenabled', 'no'), @('bootstatuspolicy', 'IgnoreAllFailures'))) {
        $r = (& $bcdedit @pre /set $guid $kv[0] $kv[1] 2>&1 | Out-String).Trim()
        $out += "$($kv[0])=$($kv[1]) exit $LASTEXITCODE"
        if ($LASTEXITCODE -ne 0) { throw "bcdedit /set $($kv[0]) failed: $r" }
    }
    if ($PfnRanges.Count) {
        $pfn = New-Object System.Collections.Generic.List[uint64]
        foreach ($r in $PfnRanges) {
            $a, $z = $r.Split(':'); $s = [Convert]::ToUInt64($a, 16); $e = [Convert]::ToUInt64($z, 16)
            if ($s -ge $e -or ($e - $s) -gt 0x10000) { throw "bad PFN range $r" }
            for ($i = $s; $i -lt $e; $i++) { $pfn.Add($i) }
        }
        $want = @($pfn | Sort-Object -Unique)
        $open = Invoke-CimMethod -Namespace root/wmi -ClassName BcdStore -MethodName OpenStore -Arguments @{ File = $StoreFile }
        if (-not $open.ReturnValue) { throw 'BcdStore.OpenStore failed' }
        $obj = Invoke-CimMethod -InputObject $open.Store -MethodName OpenObject -Arguments @{ Id = $guid }
        if (-not $obj.ReturnValue) { throw 'BcdStore.OpenObject failed' }
        $have = @()
        try { $g = Invoke-CimMethod -InputObject $obj.Object -MethodName GetElement -Arguments @{ Type = [uint32]0x1700000A } -ErrorAction Stop; if ($g.ReturnValue) { $have = @($g.Element.Integers | ForEach-Object { [uint64]$_ }) } } catch { }
        $merged = @(($have + $want) | Sort-Object -Unique)
        if ($merged.Count -ne $have.Count) {
            $set = Invoke-CimMethod -InputObject $obj.Object -MethodName SetIntegerListElement -Arguments @{ Type = [uint32]0x1700000A; Integers = [uint64[]]$merged }
            if (-not $set.ReturnValue) { throw 'SetIntegerListElement(badmemorylist) failed' }
            $g = Invoke-CimMethod -InputObject $obj.Object -MethodName GetElement -Arguments @{ Type = [uint32]0x1700000A }
            $back = @($g.Element.Integers)
            if ($back.Count -ne $merged.Count) { throw "badmemorylist read back $($back.Count) entries, expected $($merged.Count)" }
            $out += "badmemorylist set: $($merged.Count) PFNs (was $($have.Count))"
        } else { $out += "badmemorylist already holds the $($want.Count) PFNs" }
    }
    return $out
}

# SIG # Begin signature block
# MIIHVwYJKoZIhvcNAQcCoIIHSDCCB0QCAQExDzANBglghkgBZQMEAgEFADB5Bgor
# BgEEAYI3AgEEoGswaTA0BgorBgEEAYI3AgEeMCYCAwEAAAQQH8w7YFlLCE63JNLG
# KX7zUQIBAAIBAAIBAAIBAAIBADAxMA0GCWCGSAFlAwQCAQUABCCwW8Jlfbh8mZoL
# jMQ0d4Zdu/L/hoFPpLjprjVdNcmBjKCCBDYwggQyMIICmqADAgECAhAXqm8TaXXe
# rUbzsct30wuEMA0GCSqGSIb3DQEBCwUAMDExLzAtBgNVBAMMJlEycVNpZ25pbmdQ
# cm9iZS0yMDI2MTAxM1QxNzM3NDkwMDIzOTFaMB4XDTI2MTAxMjE0MzAwMloXDTI3
# MTAxMzE1NDE1MVowMTEvMC0GA1UEAwwmUTJxU2lnbmluZ1Byb2JlLTIwMjYxMDEz
# VDE3Mzc0OTAwMjM5MVowggGiMA0GCSqGSIb3DQEBAQUAA4IBjwAwggGKAoIBgQCr
# I/u++AN185IJmPUiUBYvfxxGmOcTDEGIUjmWUZ41U1H6GEVjL88wjTXvlF93jbLr
# CsOfTBM4l2BWtcMn1Up08nFdXtPdzrvRF1RZ4yiszzK9DAU8yrCCvFxoXVzSJvHx
# 3TfWSmZ5OyBRwnVVI9U9tN3XQYJDPqQsZuMMgBqWzwgkfo5DV6X4Y/WmAUD42kmR
# NrPoUm8hnigTN8W5D8IHkLd4SeupaWpA/BTQCmlDsb4wYR4atJl1JMhQXwQqxNEo
# uQtvC0t+e5YrNyr8aSQL8+ixNOxPW8iUNxobdKsYoNyglLU8/+LiABKjWvS+9f2U
# 8hje8nMu2LnCkb9YyLGe6ABUk9iE0caRyuRTw5hzZkG7L1+8csNM+1mOgOONRyQa
# W/Ojjp/m3p33FrstcLDB9pPAWIdtpIceeq1CWv9e4TYE2zDkZItBsJNh3x1qHdsc
# y8H6vofWodFTfPl4NOWC1VqxQJFDfk1KqeZ5p9yPDvVWblfXFr73GHnshWB3K3UC
# AwEAAaNGMEQwDgYDVR0PAQH/BAQDAgeAMBMGA1UdJQQMMAoGCCsGAQUFBwMDMB0G
# A1UdDgQWBBSDFgPuBKblTWhZLc1f0Bvk4WCHMDANBgkqhkiG9w0BAQsFAAOCAYEA
# jFXLHhxakyRr/z0a4/6stcjAelk7WPwZZpamDZF90ItiIThqm3MHtnxO54FAdrXb
# TDjYN2ZhV9Omc5UZtdDqUc4xgIIWcStYhW0rcSIkkwgaLhlVeTIp0rVOsBITelcy
# eK44CN2tS9p74jSpDxL9FVbXPizKXA9wEd0c84pnMOxqDA295mY90AqwWLF75Dvj
# x+zlxwJbnbVJiXuIhRn4xsLiHS6OAafmRk116JmlmD4YKLj5vFAcu3v8lH6a+Yby
# S8Ur2DpJu6P+mzPCB/YxiQCx4/VdYMGbiqQqlQRyiZrOvMgsvacuWEKw94F/VvWb
# 8H1asAUHzNed4B0FGzbqa13mic6Fl1EVhODWOX/EhKPHIL5Z5l4kv0PqjGH4K5ZY
# bMP8e8+v2uTdBm7fentD8aT35JX3RqOCRUIl3PxUGtV2wxsha7jglkAQjfgbQrzG
# 09E5kdjBVm6RMYmbjmsuCdf67fCKFYnRAvIL0fOZw+XCL7v4UBm+Y0MxRmjLNqIC
# MYICdzCCAnMCAQEwRTAxMS8wLQYDVQQDDCZRMnFTaWduaW5nUHJvYmUtMjAyNjEw
# MTNUMTczNzQ5MDAyMzkxWgIQF6pvE2l13q1G87HLd9MLhDANBglghkgBZQMEAgEF
# AKCBhDAYBgorBgEEAYI3AgEMMQowCKACgAChAoAAMBkGCSqGSIb3DQEJAzEMBgor
# BgEEAYI3AgEEMBwGCisGAQQBgjcCAQsxDjAMBgorBgEEAYI3AgEVMC8GCSqGSIb3
# DQEJBDEiBCBYyCMhtm6nZfafbPnPRjXnELViOkVDLfDRI36MAvm61TANBgkqhkiG
# 9w0BAQEFAASCAYAghj9RcMbLMbR7jbRRRqXXGjgXu3b4p+v5oPD/QdNO5NMKPlMD
# bC+/MLSf4uqdv7fM7pi4fL7AdV7TRHkuWRRZ80plw4L5bPG0S5HYpBKoBEI/igxh
# ndxw55Z+CBKa/J5IDjvudtiPVG/tXwjBLVBK7WnS/b6a2X/nvo/nZyhU92+vuHxz
# eyVP4t4XOlWgirpr5PnOMvJvYJ4uD2m7o8lbbdddzFky5y0Etb2VDSfgn9NagbXr
# eqyjPV8F3soHdlFb0pL5zirh2YlYP3LSVP+hTJJ/DgvGeXb9WJWm/w/hDzB/TvQt
# TwjFSfkst7IiqJ667KREj0S7GbjZGQhzWviI824C/iqjQiAQnYvAQiUy43UcFMBw
# /G6pcP+l+cozx/2JIALOpPSmjXYKlqFHKF/6fLjPw0/bzw+l3SshL8dqt3bAlHMz
# +OT0KuDWa0PgYWKh945ypD9JhCzZFhe0moWVCopm4A2GEtiiPw+XwQOmcI5sXvcG
# FOOKcGvse9zboQc=
# SIG # End signature block
