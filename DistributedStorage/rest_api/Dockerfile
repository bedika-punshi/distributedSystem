FROM python:3.12-slim

WORKDIR /app

COPY rest_api/requirements.txt /app/
RUN pip install --no-cache-dir -r requirements.txt

COPY rest_api/app.py /app/
COPY storage_node/proto /proto

RUN python -m grpc_tools.protoc -I/proto --python_out=. --grpc_python_out=. /proto/storage.proto

EXPOSE 8080

CMD ["python", "app.py"]
