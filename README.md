# CPP-CAM 17

Gera, só com C++20 e a STL, um vídeo de 48 s de uma dashcam que cruza com um tornado. Imagem e som são
sintetizados pelo programa; o `ffmpeg` apenas codifica o resultado.

    make                  # compila em build/tornado
    make video            # out/tornado_dashcam.mp4 (1280x720, 30 fps, com áudio)
    make preview          # meia resolução, out/preview.mp4
    make still T=29       # um quadro, out/still_29.png

Opções do executável: `--out`, `--scale 0.5`, `--from s`, `--to s`, `--frame s` (PPM), `--no-audio`,
`--no-glass` (sem gotas, limpadores e trinca), `--audio-only arq.wav`, `--threads n`.

O roteiro (velocidade, chuva, caminho do tornado, raios, queda dos postes) fica em `src/timeline.hpp`.
Requer macOS/arm64 com clang e `ffmpeg` no PATH (ou `FFMPEG=/caminho/ffmpeg`).
