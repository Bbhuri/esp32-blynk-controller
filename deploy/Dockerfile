# image ของ app: เว็บที่ build แล้ว + FastAPI  (build จากโฟลเดอร์หลักของ repo ดู docker-compose.yml)
FROM node:24-alpine AS web
WORKDIR /web
COPY demo/web/package.json demo/web/package-lock.json ./
RUN npm ci
COPY demo/web/ ./
RUN npm run build

FROM python:3.15-slim
ENV PYTHONUNBUFFERED=1 PYTHONDONTWRITEBYTECODE=1
WORKDIR /app
RUN useradd --system app
COPY demo/server/requirements.txt server/
RUN pip install --no-cache-dir -r server/requirements.txt
# โครงโฟลเดอร์ต้องเป็น server/ คู่กับ web/dist/ เพราะ app.py หาหน้าเว็บจากตรงนั้น
COPY demo/server/ server/
COPY --from=web /web/dist/ web/dist/
USER app
# ห้ามเพิ่ม --workers (เหตุผลอยู่ใน app.py)
CMD ["uvicorn", "app:app", "--app-dir", "server", "--host", "0.0.0.0", "--port", "8000"]
