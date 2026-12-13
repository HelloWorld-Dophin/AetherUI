# 把 GitHub Release 的产物搬到 Gitee 发行版。
#
# 为什么不用 CI 直接传：GitHub 的 runner 在美国，往 Gitee 传 40MB 的单文件会被限速到
# 几乎不动（实测 12 分钟一个附件都没传完）。本机在国内直连 Gitee，几秒就能传完，
# 所以这一步放在本地跑。
#
# 用法：
#   $env:GITEE_TOKEN = '你的 Gitee 私人令牌（勾 projects 权限）'
#   powershell -ExecutionPolicy Bypass -File packaging\publish-gitee.ps1 -Version 0.1.7

param(
    [Parameter(Mandatory = $true)][string]$Version,
    # 已经手动下好产物时传这个目录，跳过 GitHub 下载（国内直连 GitHub 只有几十 KB/s）。
    [string]$LocalDir = '',
    [string]$Repo = 'HelloWorld-Dophin/AetherUI',
    [string]$GiteeRepo = 'kelvinxi/AetherUI'
)

$ErrorActionPreference = 'Stop'

$token = $env:GITEE_TOKEN
if ([string]::IsNullOrWhiteSpace($token)) {
    throw '请先设置环境变量 GITEE_TOKEN（Gitee 私人令牌，勾 projects 权限）'
}

$tag = if ($Version.StartsWith('v')) { $Version } else { "v$Version" }
$github = "https://github.com/$Repo/releases/tag/$tag"
$api = "https://gitee.com/api/v5/repos/$GiteeRepo"

# ---------------------------------------------------------------- 1. 收集产物
if (-not [string]::IsNullOrWhiteSpace($LocalDir)) {
    if (-not (Test-Path $LocalDir)) {
        throw "目录不存在：$LocalDir"
    }
    $dir = (Resolve-Path $LocalDir).Path
    $files = @(Get-ChildItem -Path $dir -File | Where-Object { $_.Extension -in '.exe', '.deb' })
    if ($files.Count -eq 0) {
        throw "目录里没有 .exe / .deb 产物：$dir"
    }
    Write-Host "使用本地目录：$dir（$($files.Count) 个文件）"
} else {
    Write-Host "查询 GitHub Release: $tag"
    $headers = @{ 'User-Agent' = 'aetherui'; 'Accept' = 'application/vnd.github+json' }
    $rel = Invoke-RestMethod -Uri "https://api.github.com/repos/$Repo/releases/tags/$tag" -Headers $headers
    $assets = @($rel.assets)
    if ($assets.Count -eq 0) {
        throw "GitHub 上没有 $tag 的产物，先让 Actions 跑完"
    }

    # ------------------------------------------------------------ 2. 下载到临时目录
    $dir = Join-Path $env:TEMP "aetherui-$tag"
    New-Item -ItemType Directory -Path $dir -Force | Out-Null
    foreach ($a in $assets) {
        $dest = Join-Path $dir $a.name
        if ((Test-Path $dest) -and ((Get-Item $dest).Length -eq $a.size)) {
            Write-Host "已存在，跳过：$($a.name)"
            continue
        }
        Write-Host "下载 $($a.name) ($([math]::Round($a.size / 1MB, 1))MB)"
        curl.exe -L --retry 3 --retry-delay 2 -o "$dest" "$($a.browser_download_url)"
        if (-not (Test-Path $dest)) { throw "下载失败：$($a.name)" }
    }
    $files = @(Get-ChildItem -Path $dir -File)
}

# ---------------------------------------------------------------- 3. 重建 Gitee 发行版
Write-Host '清理 Gitee 上的同名发行版'
$existing = curl.exe -s "$api/releases/tags/$tag`?access_token=$token" | ConvertFrom-Json
if ($null -ne $existing -and $null -ne $existing.id) {
    curl.exe -s -X DELETE "$api/releases/$($existing.id)?access_token=$token" | Out-Null
    Write-Host "已删除旧发行版 $($existing.id)"
}

Write-Host "创建 Gitee 发行版 $tag"
$body = "详细更新内容见 $github"
$created = curl.exe -s -X POST "$api/releases" `
    --data-urlencode "access_token=$token" `
    --data-urlencode "tag_name=$tag" `
    --data-urlencode "name=$tag" `
    --data-urlencode "target_commitish=main" `
    --data-urlencode "body=$body" | ConvertFrom-Json

if ($null -eq $created.id) {
    throw "创建发行版失败：$($created | ConvertTo-Json -Compress)"
}
$releaseId = $created.id
Write-Host "发行版 id=$releaseId"

# ---------------------------------------------------------------- 4. 逐个上传附件
$failed = 0
foreach ($f in $files) {
    Write-Host "上传 $($f.Name) ($([math]::Round($f.Length / 1MB, 1))MB)"
    $result = curl.exe -s -X POST "$api/releases/$releaseId/attach_files" `
        -F "access_token=$token" `
        -F "file=@$($f.FullName)" | ConvertFrom-Json
    if ([string]::IsNullOrEmpty($result.browser_download_url)) {
        Write-Host "  失败：$($result | ConvertTo-Json -Compress)"
        $failed++
    } else {
        Write-Host "  $($result.browser_download_url)"
    }
}

if ($failed -gt 0) {
    throw "$failed 个附件上传失败"
}

# ---------------------------------------------------------------- 5. 同步 changelog.json
# CI 不再往 Gitee 推代码，应用读的那份更新日志由这里补上，否则「检查更新」会停在旧版本。
$changelogPath = Join-Path (Split-Path -Parent $PSScriptRoot) 'changelog.json'
if (Test-Path $changelogPath) {
    Write-Host '同步 changelog.json'
    $bytes = [IO.File]::ReadAllBytes($changelogPath)
    $meta = curl.exe -s "$api/contents/changelog.json?access_token=$token" | ConvertFrom-Json
    if ($null -ne $meta.sha) {
        $payload = @{
            access_token = $token
            content      = [Convert]::ToBase64String($bytes)
            sha          = $meta.sha
            message      = "docs: update changelog $tag"
        } | ConvertTo-Json -Compress
        $tmp = Join-Path $env:TEMP "gitee-changelog-$tag.json"
        Set-Content -Path $tmp -Value $payload -Encoding ascii
        $result = curl.exe -s -X PUT "$api/contents/changelog.json" `
            -H 'Content-Type: application/json' --data-binary "@$tmp" | ConvertFrom-Json
        Remove-Item $tmp -ErrorAction SilentlyContinue
        if ($null -eq $result.content.sha) {
            Write-Host "  失败：$($result | ConvertTo-Json -Compress)"
        } else {
            Write-Host '  已更新'
        }
    }
}

Write-Host ''
Write-Host "完成：https://gitee.com/$GiteeRepo/releases/tag/$tag"
Write-Host "临时文件在 $dir（可删）"
