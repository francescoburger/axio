#!/usr/bin/env python3
"""Check real OSC from the XIAO; does not apply settings. Calibrates only with --calibrate."""
import argparse
import json
import math
from pathlib import Path
import select
import socket
import sys
import time
from osc_receiver import decode_packet, OSCError
from analyze_capture import summarize
from hardware_test import Client
from osc_config import normalize_calibration


def osc_string(value):
    raw=value.encode('ascii')+b'\0'
    return raw+b'\0'*(-len(raw)%4)


def check_message(message, definition, device_id):
    expected=definition['address'].replace('{id}',device_id)
    if message['address']!=expected:
        raise ValueError('Unexpected address: '+message['address'])
    if message['types']!=','+'f'*len(definition['fields']):
        raise ValueError('Unexpected argument types/count')
    if bool(message['bundle_timetags'])!=definition['bundle']:
        raise ValueError('Unexpected bundle')
    if not all(isinstance(v,(int,float)) and math.isfinite(v) for v in message['values']):
        raise ValueError('Nonfinite OSC value')
    # Nominal ranges are deliberately not clamped or rejected.


def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--config',type=Path,required=True)
    p.add_argument('--tracker-ip',required=True,
                   help='Axio IPv4 address, usually 192.168.4.1 on its access point')
    p.add_argument('--bind',default='0.0.0.0',help='Local receiver IPv4 address. Defaults to all interfaces.')
    p.add_argument('--duration',type=float,default=10)
    p.add_argument('--serial-port',help='Optional: read CONFIG GET and METRICS before/after')
    p.add_argument('--calibrate','--tare',dest='calibrate',action='store_true',
                   help='Send a calibration command to the configured listen port. Changes RAM references and requires an enabled acknowledgement.')
    p.add_argument('--report',type=Path,required=True)
    a=p.parse_args()
    if not math.isfinite(a.duration) or a.duration<=0:
        p.error('Duration must be positive and finite')
    if a.report.exists():
        p.error('Report already exists: choose a new name')
    try:config=normalize_calibration(json.loads(a.config.read_text()))
    except ValueError as exc:p.error(str(exc))
    if a.calibrate and not config['ack']['enabled']:
        p.error('--calibrate requires enabled ACK in the already applied configuration')
    report=dict(schema=1,tests=[],hardware_executed=False,calibration_requested=a.calibrate,configuration_changed=False)
    def record(name,result,detail):
        report['tests'].append(dict(name=name,result=result,detail=detail))
    sockets=[];serial_port=None;rows=[];counts={};ack_count=0
    try:
        ports={d['port'] for d in config['destinations']}
        for port in ports:
            sock=socket.socket(socket.AF_INET,socket.SOCK_DGRAM);sockets.append(sock)
            sock.bind((a.bind,port))
        expected={}
        for i,m in enumerate(config['messages']):
            address=m['address'].replace('{id}',config['id'])
            for route in m['destinations']:
                port=config['destinations'][route]['port']
                expected[(port,address)]=m;counts[(port,address)]=0
        if a.serial_port:
            import serial
            serial_port=serial.Serial(a.serial_port,115200,timeout=.05,write_timeout=2,exclusive=True)
            client=Client(serial_port,2)
            active=normalize_calibration(client.request('CONFIG GET'))
            record('configuration', 'PASS' if active==config else 'FAIL',active)
            before=client.request('METRICS')
            report['metrics_before']=before
        start=time.monotonic();sent_calibration=False
        while time.monotonic()-start<a.duration:
            if a.calibrate and not sent_calibration:
                payload=osc_string(config['calibration_address'].replace('{id}',config['id']))+osc_string(',')
                sockets[0].sendto(payload,(a.tracker_ip,config['listen_port']));sent_calibration=True
            ready,_,_=select.select(sockets,[],[],min(.1,a.duration))
            for sock in ready:
                data,peer=sock.recvfrom(65535)
                if peer[0]!=a.tracker_ip:
                    continue
                report['hardware_executed']=True
                port=sock.getsockname()[1]
                row=dict(source_ip=peer[0],source_port=peer[1],received_monotonic_ns=time.monotonic_ns(),listen_port=port)
                try:
                    messages=decode_packet(data);row['messages']=messages
                    for m in messages:
                        key=(port,m['address'])
                        ack=config['ack']
                        ack_port=config['destinations'][ack['destination']]['port']
                        if a.calibrate and port==ack_port and m['address']==ack['address'].replace('{id}',config['id']):
                            if m['types']!=',i' or m['values']!=[1]:
                                raise ValueError('Invalid ACK')
                            ack_count+=1
                        else:
                            if key not in expected:
                                raise ValueError('Unexpected routing/address: '+str(key))
                            check_message(m,expected[key],config['id']);counts[key]+=1
                except (OSCError,ValueError) as exc:
                    row['error']=str(exc)
                rows.append(row)
        record('osc_format_routing', 'PASS' if rows and not any('error' in r for r in rows) else 'FAIL',
               [r['error'] for r in rows if 'error' in r])
        record('messages_received','PASS' if counts and all(counts.values()) else 'FAIL',
               [dict(port=k[0],address=k[1],received=v) for k,v in counts.items()])
        record('calibration_ack',('PASS' if ack_count==1 else 'FAIL') if a.calibrate else 'NOT RUN',dict(acknowledgements=ack_count))
        report['receive_statistics']=[dict(listen_port=port,streams=summarize([r for r in rows if r['listen_port']==port]))
                                      for port in sorted(ports)]
        if serial_port:
            report['metrics_after']=client.request('METRICS')
    except (OSError,ImportError,ValueError,RuntimeError,KeyError) as exc:
        record('hardware','FAIL',str(exc))
    finally:
        for sock in sockets:sock.close()
        if serial_port:serial_port.close()
    a.report.parent.mkdir(parents=True,exist_ok=True)
    with a.report.open('x') as stream:
        json.dump(report,stream,indent=2,allow_nan=False);stream.write('\n')
    print(json.dumps(report,indent=2,allow_nan=False))
    return int(any(t['result']=='FAIL' for t in report['tests']))


if __name__=='__main__':
    sys.exit(main())
