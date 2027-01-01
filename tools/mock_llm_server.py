import json, sys
from http.server import BaseHTTPRequestHandler, HTTPServer

class H(BaseHTTPRequestHandler):
    def do_POST(self):
        n = int(self.headers.get('Content-Length', 0))
        body = self.rfile.read(n)
        content = '，想先去学校把手续办了'
        try:
            req = json.loads(body)
            with open('mock_llm_last_request.json', 'w', encoding='utf-8') as f:
                json.dump(req, f, ensure_ascii=False, indent=1)
            if not req.get('messages'):
                content = ''
            else:
                last = str(req['messages'][-1].get('content', ''))
                if '待校对文本：' in last:
                    tail = last.split('待校对文本：', 1)[1].split('\n校对结果：', 1)[0].strip()
                    content = tail.replace('核算检测', '核酸检测')
        except Exception:
            content = ''
        resp = {'id': 'mock', 'object': 'chat.completion', 'choices': [{'index': 0, 'message': {'role': 'assistant', 'content': content}, 'finish_reason': 'stop'}]}
        data = json.dumps(resp, ensure_ascii=False).encode('utf-8')
        self.send_response(200)
        self.send_header('Content-Type', 'application/json; charset=utf-8')
        self.send_header('Content-Length', str(len(data)))
        self.end_headers()
        self.wfile.write(data)
    def log_message(self, *a): pass

if __name__ == '__main__':
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 18080
    HTTPServer(('127.0.0.1', port), H).serve_forever()