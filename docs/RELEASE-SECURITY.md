# Release integrity and antivirus transparency / Integridade e transparência antivírus

## v2.1.9 — 2026-12-21

[Official release / Release oficial](https://github.com/Rickubik/Rickubik-TwinSnakes-PC/releases/tag/v2.1.9)

All six public packages were downloaded from the official release and their SHA-256 digests matched GitHub's published asset digests. The VirusTotal results below are observations on 2026-12-21 (UTC), not a safety certification. Live results may change. Pending entries have no confirmed completed report at the time of this record.

Os seis pacotes públicos foram baixados da release oficial e seus SHA-256 conferidos com os hashes publicados pelo GitHub. Os resultados abaixo foram consultados em 21/12/2026 (UTC), não constituem certificação de segurança e podem mudar. Entradas pendentes ainda não têm análise concluída confirmada.

| Release asset | SHA-256 | Observed detection count / Detecções observadas |
|---|---|---|
| [MGSTT-2.1.9-Android-arm64-USA-teste.apk](https://github.com/Rickubik/Rickubik-TwinSnakes-PC/releases/download/v2.1.9/MGSTT-2.1.9-Android-arm64-USA-teste.apk) | `32cfa1b053e4988aae5d727cb877e1a23862f4b164dab12bb4256da598f011a2` | [0/68](https://www.virustotal.com/gui/file/32cfa1b053e4988aae5d727cb877e1a23862f4b164dab12bb4256da598f011a2) |
| [MGSTT-2.1.9-Instalador.zip](https://github.com/Rickubik/Rickubik-TwinSnakes-PC/releases/download/v2.1.9/MGSTT-2.1.9-Instalador.zip) | `eee6287dedaf5d27b9cc34eb2c755233ba87fa7501b0af25ec1a8431c91fbbde` | Pending verification / Verificação pendente |
| [MGSTT-2.1.9-Linux-x86_64.tar.gz](https://github.com/Rickubik/Rickubik-TwinSnakes-PC/releases/download/v2.1.9/MGSTT-2.1.9-Linux-x86_64.tar.gz) | `0773533a01732c6cb3d69f2e7855cd0ea65e6bbacbfc398c40234d995aeb316e` | Pending verification / Verificação pendente |
| [MGSTT-2.1.9-RecompLauncher.zip](https://github.com/Rickubik/Rickubik-TwinSnakes-PC/releases/download/v2.1.9/MGSTT-2.1.9-RecompLauncher.zip) | `838977bce2269fcba5d207ed4297b50e1dac1d664a0bfcba3411524f0b49918c` | [1/59 — Bkav Pro](https://www.virustotal.com/gui/file/838977bce2269fcba5d207ed4297b50e1dac1d664a0bfcba3411524f0b49918c) |
| [MGSTT-2.1.9-source.zip](https://github.com/Rickubik/Rickubik-TwinSnakes-PC/releases/download/v2.1.9/MGSTT-2.1.9-source.zip) | `11452393ffec3dafe49ebb1e87dbe53bf3a3a4d18a250f6c25bce714c7eb8dba` | Pending verification / Verificação pendente |
| [MGSTT-2.1.9-x86_64.AppImage](https://github.com/Rickubik/Rickubik-TwinSnakes-PC/releases/download/v2.1.9/MGSTT-2.1.9-x86_64.AppImage) | `20b9b8d097973878be9a0686fe6a332cf247f0c6aada325ecb971419a8825707` | [0/57](https://www.virustotal.com/gui/file/20b9b8d097973878be9a0686fe6a332cf247f0c6aada325ecb971419a8825707) |

## RecompLauncher ZIP — individual binary findings

All 12 executable and DLL members were hashed without executing them. Existing VirusTotal reports were located for all 12. Nine had zero detections at inspection; three had detections:

| Internal path | Observed detections | Report |
|---|---|---|
| `MGSTT.exe` (root, 17.84 MiB) | 4/63: Bkav Pro (W32.Malware.9ECF0237), CrowdStrike Falcon (Win/malicious_confidence_60% (W)), Symantec (ML.Attribute.HighConfidence), Trapmine (Suspicious.low.ml.score) | [VirusTotal](https://www.virustotal.com/gui/file/40986651655e568cc7de3e2706d8605085123ee82d5c872e99773f81affcf1dd) |
| `bin/MGSTT.exe` | 1/69: Microsoft (Trojan:Win32/Wacatac.B!ml) | [VirusTotal](https://www.virustotal.com/gui/file/1a4c946d6395c7e060f8ab953b48834c4101a04dfb04c7d767dee14bb5dc9a01) |
| `bin/mgstt_GGSJA4.dll` | 1/68: Trapmine (Suspicious.low.ml.score) | [VirusTotal](https://www.virustotal.com/gui/file/f2f172268174ee7d7457c6cc09708bfc2585592b361212cc6837f3f03590feb5) |

The identical Bkav signature in the root executable is a lead for investigation, not proof of the archive scanner's internal attribution. These detections are **unresolved**. Neither a heuristic label nor a low detection count establishes a false positive. Review build provenance, dependencies, source-to-binary correspondence and runtime behavior in an isolated environment; submit the exact samples to the reporting vendors for review. Do not bypass or disable security protections. A zero detection count is not proof of safety.

A mesma assinatura Bkav no executável da raiz é uma pista, não prova de atribuição interna do scanner. As detecções estão **em investigação**. Não desative proteções de segurança. Uma baixa contagem de detecções não confirma falso positivo; zero detecções não garante segurança. A revisão deve verificar a procedência da compilação, dependências, correspondência entre fonte e binário e comportamento em ambiente isolado, e solicitar avaliação dos fabricantes.

[Official VirusTotal guidance / Orientação oficial](https://docs.virustotal.com/docs/false-positive-contacts)
